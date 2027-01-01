#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <SD.h>
#include <JPEGDEC.h>
#include <SPI.h>
#include <XPT2046_Touchscreen.h>
#include <TFT_eSPI.h>
#include <WebServer.h>
#include <AudioFileSourceHTTPStream.h>
#include <AudioGeneratorMP3.h>
#include <AudioOutputI2S.h>
#include <string.h>
#if __has_include("secrets.h")
  #include "secrets.h"
#else
  #define VISION_WIFI_SSID ""
  #define VISION_WIFI_PASSWORD ""
  #define VISION_API_URL ""
  #define VISION_DEVICE_TOKEN ""
  #define VISION_ROOT_CA_CERT ""
  #define VISION_MEDIA_WEB_PASSWORD ""
#endif

#ifndef VISION_ROOT_CA_CERT
  #define VISION_ROOT_CA_CERT ""
#endif
#ifndef VISION_MEDIA_WEB_PASSWORD
  #define VISION_MEDIA_WEB_PASSWORD ""
#endif

// CYD ESP32-2432S028R: ILI9341 TFT + XPT2046 touch.
// TFT_eSPI pin/controller setup is supplied in platformio.ini build_flags.

TFT_eSPI tft = TFT_eSPI();
SPIClass touchSPI(VSPI);
XPT2046_Touchscreen touch(33, 36);
Preferences prefs;
JPEGDEC jpegDecoder;
WebServer mediaWeb(80);
AudioGeneratorMP3 *mp3 = nullptr;
AudioFileSourceHTTPStream *audioSource = nullptr;
AudioOutputI2S *audioOutput = nullptr;
String nowPlaying = "";

static constexpr uint8_t MAX_IMAGES = 12;
static constexpr int16_t HEADER_H = 34;
static constexpr int16_t ROW_H = 28;
static constexpr uint8_t SD_CS = 5;
static constexpr uint32_t MAX_IMAGE_BYTES = 4UL * 1024UL * 1024UL;
static constexpr uint16_t DOWNLOAD_BUFFER_SIZE = 512;

struct CloudImage {
  String key;
  String name;
};

CloudImage images[MAX_IMAGES];
uint8_t imageCount = 0;
int16_t selectedIndex = -1;
String wallpaperKey;
String statusText = "Starting...";
bool busy = false;
uint8_t bootLogLine = 0;

static constexpr uint8_t MAX_MEDIA_FILES = 16;
struct MediaEntry { String name; String path; String key; uint32_t size; };
MediaEntry mediaFiles[MAX_MEDIA_FILES];
uint8_t mediaCount = 0;
int8_t mediaSelected = -1;
bool browsingVideo = false;


void renderGallery();
void renderHome();
void renderWallpaper();
void setSelectedWallpaper();
void renderMediaHome();
void fetchCloudMedia(bool video);
bool cacheSelectedMedia();

enum Screen : uint8_t { SCREEN_HOME, SCREEN_GALLERY, SCREEN_WALLPAPER, SCREEN_PREVIEW, SCREEN_SETTINGS, SCREEN_MEDIA, SCREEN_MEDIA_LIST };
Screen currentScreen = SCREEN_HOME;

const char MEDIA_WEB_PAGE[] PROGMEM = R"HTML(
<!doctype html><html lang="en"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>VANTERION Media</title><style>
*{box-sizing:border-box}body{margin:0;background:#090b10;color:#f4f6fa;font:16px system-ui;display:grid;min-height:100vh;place-items:center}
main{width:min(92vw,440px);padding:26px;background:#141821;border:1px solid #283142;border-radius:22px}
h1{font-size:22px;margin:0 0 6px}p{color:#9ba7b8;font-size:14px}
input{width:100%;padding:14px;border-radius:12px;border:1px solid #39465a;background:#0c1018;color:white;margin:12px 0}
button{border:0;border-radius:12px;padding:13px 18px;background:#526dff;color:white;font-weight:650;margin:4px}
button.secondary{background:#30394a}input[type=range]{padding:0;accent-color:#7185ff}
#status{min-height:22px;color:#aab8ff;font-size:13px}
</style><main><h1>VANTERION MEDIA</h1><p>Stream MP3 to your device speaker over Wi-Fi. Nothing is saved.</p>
<form id="play"><input id="password" type="password" required autocomplete="current-password" placeholder="Media control password"><input id="url" type="url" required placeholder="http://example.com/song.mp3"><button>Play</button><button class="secondary" type="button" id="stop">Stop</button></form>
<p>Volume</p><input id="volume" type="range" min="0" max="100" value="65"><div id="status">Ready</div>
<script>
const status=document.querySelector('#status');
async function send(path,body){try{const password=document.querySelector('#password').value;const r=await fetch(path,{method:body?'POST':'GET',headers:{'Content-Type':'application/json','Authorization':'Bearer '+password},body:body?JSON.stringify(body):undefined});const j=await r.json();status.textContent=j.message||j.error||r.statusText;}catch(e){status.textContent='Cannot reach device';}}
document.querySelector('#play').onsubmit=e=>{e.preventDefault();send('/api/play',{url:document.querySelector('#url').value});};
document.querySelector('#stop').onclick=()=>send('/api/stop');
document.querySelector('#volume').oninput=e=>send('/api/volume',{value:Number(e.target.value)/100});
</script></main></html>)HTML";

void stopAudio() {
  if (mp3) { if (mp3->isRunning()) mp3->stop(); delete mp3; mp3 = nullptr; }
  if (audioSource) { delete audioSource; audioSource = nullptr; }
  nowPlaying = "";
}

bool configureTls(WiFiClientSecure &tls) {
  if (strlen(VISION_ROOT_CA_CERT) == 0) {
    statusText = "Set trusted root CA certificate in secrets.h";
    return false;
  }
  tls.setCACert(VISION_ROOT_CA_CERT);
  return true;
}

bool secureMediaTokenMatches(const String &authorization) {
  const char prefix[] = "Bearer ";
  if (!authorization.startsWith(prefix)) return false;
  const String supplied = authorization.substring(sizeof(prefix) - 1);
  const size_t expectedLength = strlen(VISION_MEDIA_WEB_PASSWORD);
  const size_t suppliedLength = supplied.length();
  size_t difference = expectedLength ^ suppliedLength;
  for (size_t i = 0; i < expectedLength; ++i) {
    const uint8_t actual = i < suppliedLength ? (uint8_t)supplied[i] : 0;
    difference |= (size_t)(actual ^ (uint8_t)VISION_MEDIA_WEB_PASSWORD[i]);
  }
  return difference == 0;
}

bool authorizeMediaRequest() {
  if (strlen(VISION_MEDIA_WEB_PASSWORD) < 16) {
    mediaWeb.send(503, "application/json", "{\"error\":\"Media control password is not configured\"}");
    mediaWeb.send(401, "application/json", "{\"error\":\"Unauthorized\"}");
  }
  if (!secureMediaTokenMatches(mediaWeb.header("Authorization"))) {
    mediaWeb.send(401, "application/json", "{\\"error\\":\\"Unauthorized\\"}");
    return false;
  }
  return true;
}

void beginWebMedia() {
  if (strlen(VISION_MEDIA_WEB_PASSWORD) < 16) {
    Serial.println("[MEDIA WEB] Disabled: configure VISION_MEDIA_WEB_PASSWORD (minimum 16 characters).");
    return;
  }
  const char *headerKeys[] = {"Authorization"};
  mediaWeb.collectHeaders(headerKeys, 1);
  mediaWeb.on("/", HTTP_GET, []() {
    mediaWeb.send_P(200, "text/html; charset=utf-8", MEDIA_WEB_PAGE);
  });
  mediaWeb.on("/api/status", HTTP_GET, []() {
    if (!authorizeMediaRequest()) return;
    mediaWeb.send(200, "application/json", String("{\"playing\":") + (mp3 && mp3->isRunning() ? "true" : "false") + ",\"name\":\"" + nowPlaying + "\"}");
  });
  mediaWeb.on("/api/play", HTTP_POST, []() {
    if (!authorizeMediaRequest()) return;
    DynamicJsonDocument body(768);
    if (deserializeJson(body, mediaWeb.arg("plain"))) {
      mediaWeb.send(400, "application/json", "{\"error\":\"Invalid JSON\"}"); return;
    }
    String url = body["url"] | "";
    url.trim();
    if (!url.startsWith("http://") || !url.endsWith(".mp3")) {
      mediaWeb.send(400, "application/json", "{\"error\":\"Use a direct HTTP MP3 URL ending in .mp3\"}"); return;
    }
    stopAudio();
    audioSource = new AudioFileSourceHTTPStream(url.c_str());
    mp3 = new AudioGeneratorMP3();
    if (!audioSource || !mp3 || !mp3->begin(audioSource, audioOutput)) {
      stopAudio();
      mediaWeb.send(502, "application/json", "{\"error\":\"Could not start MP3 stream\"}"); return;
    }
    nowPlaying = url.substring(url.lastIndexOf('/') + 1);
    mediaWeb.send(200, "application/json", "{\"message\":\"Playing on device speaker\"}");
  });
  mediaWeb.on("/api/stop", HTTP_POST, []() {
    if (!authorizeMediaRequest()) return;
    stopAudio();
    mediaWeb.send(200, "application/json", "{\"message\":\"Stopped\"}");
  });
  mediaWeb.on("/api/volume", HTTP_POST, []() {
    if (!authorizeMediaRequest()) return;
    DynamicJsonDocument body(128);
    if (deserializeJson(body, mediaWeb.arg("plain"))) {
      mediaWeb.send(400, "application/json", "{\"error\":\"Invalid JSON\"}"); return;
    }
    float value = body["value"] | 0.65f;
    value = constrain(value, 0.0f, 1.0f);
    if (audioOutput) audioOutput->SetGain(value);
    mediaWeb.send(200, "application/json", "{\"message\":\"Volume updated\"}");
  });
  mediaWeb.begin();
  Serial.printf("[MEDIA WEB] http://%s/\n", WiFi.localIP().toString().c_str());
}

void handleWebMedia() {
  mediaWeb.handleClient();
  if (mp3 && mp3->isRunning() && !mp3->loop()) {
    mp3->stop();
    if (audioSource) { delete audioSource; audioSource = nullptr; }
    delete mp3; mp3 = nullptr;
    nowPlaying = "";
  }
}

// Initial raw range; verify on the physical panel and tune if taps are offset.
static constexpr int TOUCH_X_MIN = 200;
static constexpr int TOUCH_X_MAX = 3850;
static constexpr int TOUCH_Y_MIN = 200;
static constexpr int TOUCH_Y_MAX = 3850;

bool readTouch(uint16_t &screenX, uint16_t &screenY) {
  if (!touch.touched()) return false;
  const TS_Point point = touch.getPoint();
  int x = map(point.x, TOUCH_X_MIN, TOUCH_X_MAX, 0, 319);
  int y = map(point.y, TOUCH_Y_MIN, TOUCH_Y_MAX, 0, 239);
  screenX = (uint16_t)constrain(x, 0, 319);
  screenY = (uint16_t)constrain(y, 0, 239);
  return true;
}

String apiBase() {
  String value = String(VISION_API_URL);
  while (value.endsWith("/")) value.remove(value.length() - 1);
  return value;
}

void drawHeader(const char *title) {
  tft.fillScreen(TFT_BLACK);
  tft.fillRect(0, 0, 320, HEADER_H, 0x18E3);
  tft.setTextColor(TFT_WHITE, 0x18E3);
  tft.drawString("VANTERION", 9, 5, 2);
  tft.setTextColor(TFT_CYAN, 0x18E3);
  tft.drawRightString(title, 310, 8, 2);
  tft.drawFastHLine(0, HEADER_H, 320, TFT_DARKGREY);
}

void drawButton(int16_t x, int16_t y, int16_t w, int16_t h, const char *label, uint16_t color) {
  tft.fillRoundRect(x, y, w, h, 7, color);
  tft.drawRoundRect(x, y, w, h, 7, TFT_WHITE);
  tft.setTextColor(TFT_WHITE, color);
  tft.drawCentreString(label, x + w / 2, y + (h - 16) / 2, 2);
}

void showMessage(const String &message, uint16_t color = TFT_WHITE) {
  tft.fillRect(8, 48, 304, 30, TFT_BLACK);
  tft.setTextColor(color, TFT_BLACK);
  tft.drawCentreString(message, 160, 55, 2);
}

String encodePathPart(const String &value) {
  const char hex[] = "0123456789ABCDEF";
  String encoded;
  encoded.reserve(value.length() * 3);
  for (size_t i = 0; i < value.length(); ++i) {
    const uint8_t c = (uint8_t)value[i];
    const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
      (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
    if (safe) encoded += (char)c;
    else {
      encoded += '%';
      encoded += hex[c >> 4];
      encoded += hex[c & 0x0F];
    }
  }
  return encoded;
}

// JPEGDEC stream callbacks: avoid the optional FS_H File& overload,
// which is declared by some builds but not linked by this library configuration.
int32_t jpegFileRead(JPEGFILE *handle, uint8_t *buffer, int32_t length) {
  if (!handle || !handle->fHandle || length <= 0) return 0;
  File *file = static_cast<File *>(handle->fHandle);
  return (int32_t)file->read(buffer, (size_t)length);
}

int32_t jpegFileSeek(JPEGFILE *handle, int32_t position) {
  if (!handle || !handle->fHandle || position < 0) return 0;
  File *file = static_cast<File *>(handle->fHandle);
  return file->seek((uint32_t)position, SeekSet) ? 1 : 0;
}

void jpegFileClose(void *handle) {
  // The caller owns the File object and closes it after JPEGDEC::close().
  (void)handle;
}

int jpegDrawBlock(JPEGDRAW *block) {
  // JPEGDEC sends one small MCU block at a time; no full-screen sprite.
  tft.pushImage(block->x, block->y, block->iWidth, block->iHeight, block->pPixels);
  return 1;
}

void restoreTouchBus() {
  touchSPI.end();
  touchSPI.begin(25, 39, 32, 33); // XPT2046 SCK, MISO, MOSI, CS
  touch.begin(touchSPI);
  touch.setRotation(1);
}

void bootLog(const String &message, uint16_t color = TFT_WHITE) {
  Serial.println("[BOOT] " + message);
  if (bootLogLine == 0) {
    drawHeader("SYSTEM CHECK");
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.drawString("Hardware diagnostics", 10, 42, 1);
  }
  const int16_t y = 62 + (bootLogLine % 7) * 23;
  if (bootLogLine >= 7) {
    tft.fillRect(0, 58, 320, 174, TFT_BLACK);
    bootLogLine = 0;
  }
  tft.fillRect(8, y, 304, 20, TFT_BLACK);
  tft.setTextColor(color, TFT_BLACK);
  String line = message;
  if (line.length() > 38) line = line.substring(0, 35) + "...";
  tft.drawString(line, 10, y + 2, 2);
  bootLogLine++;
}

bool runSdDiagnostics() {
  bootLog("SD: initializing SPI bus", TFT_CYAN);
  touchSPI.end();
  touchSPI.begin(18, 19, 23, SD_CS); // microSD SCK, MISO, MOSI, CS
  if (!SD.begin(SD_CS, touchSPI, 4000000)) {
    SD.end();
    restoreTouchBus();
    bootLog("SD: MOUNT FAILED - check card/wiring", TFT_RED);
    return false;
  }

  const uint8_t type = SD.cardType();
  if (type == CARD_NONE) {
    SD.end();
    restoreTouchBus();
    bootLog("SD: no card detected", TFT_RED);
    return false;
  }
  const uint64_t capacityMB = SD.cardSize() / (1024ULL * 1024ULL);
  const char *typeName = type == CARD_MMC ? "MMC" : (type == CARD_SD ? "SDSC" : "SDHC/SDXC");
  bootLog(String("SD: detected ") + typeName + " " + String((unsigned long)capacityMB) + "MB", TFT_GREEN);

  const char *testPath = "/vision_test.tmp";
  SD.remove(testPath);
  File testFile = SD.open(testPath, FILE_WRITE);
  if (!testFile) {
    SD.end();
    restoreTouchBus();
    bootLog("SD: WRITE TEST FAILED", TFT_RED);
    return false;
  }

  const uint8_t testData[] = {'V','T','R','N','_','S','D','_','O','K'};
  const size_t written = testFile.write(testData, sizeof(testData));
  testFile.flush();
  testFile.close();
  if (written != sizeof(testData)) {
    SD.remove(testPath);
    SD.end();
    restoreTouchBus();
    bootLog("SD: WRITE TEST FAILED", TFT_RED);
    return false;
  }
  bootLog("SD: write test passed", TFT_GREEN);

  File readFile = SD.open(testPath, FILE_READ);
  bool readOk = readFile && readFile.size() == sizeof(testData);
  if (readOk) {
    for (size_t i = 0; i < sizeof(testData); ++i) {
      if (readFile.read() != testData[i]) {
        readOk = false;
        break;
      }
    }
  }
  if (readFile) readFile.close();
  SD.remove(testPath);
  SD.end();
  restoreTouchBus();

  if (!readOk) {
    bootLog("SD: READ/VERIFY FAILED", TFT_RED);
    return false;
  }
  bootLog("SD: read/verify passed", TFT_GREEN);
  bootLog("SD: READY (filesystem mounted)", TFT_GREEN);
  return true;
}

bool startSdBus() {
  touchSPI.end();
  touchSPI.begin(18, 19, 23, SD_CS); // CYD microSD SCK, MISO, MOSI, CS
  if (!SD.begin(SD_CS, touchSPI, 4000000)) {
    SD.end();
    restoreTouchBus();
    statusText = "SD card not ready";
    return false;
  }
  return true;
}

bool downloadJpegToSd(const String &key) {
  if (apiBase().isEmpty() || String(VISION_DEVICE_TOKEN).isEmpty()) {
    statusText = "Set API URL and device token";
    return false;
  }
  if (WiFi.status() != WL_CONNECTED) {
    statusText = "Wi-Fi disconnected";
    return false;
  }
  if (ESP.getFreeHeap() < 60000) {
    statusText = "Low RAM: wait and retry";
    return false;
  }

  const String path = "/vision.tmp";
  prefs.begin("vision", true);
  const String cachedKey = prefs.getString("cacheKey", "");
  prefs.end();
  if (cachedKey == key && SD.exists(path)) {
    statusText = "Using SD image cache";
    return true;
  }

  SD.remove(path);
  File output = SD.open(path, FILE_WRITE);
  if (!output) {
    statusText = "Cannot create SD cache file";
    return false;
  }

  WiFiClientSecure tls;
  // Prototype only. Production firmware must validate the Worker TLS certificate.
  if (!configureTls(tls)) return false;
  HTTPClient http;
  const String url = apiBase() + "/api/files/" + encodePathPart(key);
  if (!http.begin(tls, url)) {
    output.close();
    SD.remove(path);
    statusText = "Cannot open image URL";
    return false;
  }

  http.setTimeout(15000);
  http.addHeader("Authorization", String("Bearer ") + VISION_DEVICE_TOKEN);
  const char *headerNames[] = {"Content-Type"};
  http.collectHeaders(headerNames, 1);
  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    statusText = "Image HTTP " + String(code);
    http.end();
    output.close();
    SD.remove(path);
    return false;
  }

  String contentType = http.header("Content-Type");
  contentType.toLowerCase();
  if (!contentType.startsWith("image/jpeg") && !contentType.startsWith("image/jpg")) {
    statusText = "Only JPEG images are supported now";
    http.end();
    output.close();
    SD.remove(path);
    return false;
  }

  const int expectedBytes = http.getSize();
  if (expectedBytes == 0 || expectedBytes > (int)MAX_IMAGE_BYTES) {
    statusText = "JPEG exceeds 4 MB limit";
    http.end();
    output.close();
    SD.remove(path);
    return false;
  }

  Stream *stream = http.getStreamPtr();
  uint8_t buffer[DOWNLOAD_BUFFER_SIZE];
  uint32_t received = 0;
  uint32_t lastDataAt = millis();
  bool writeOk = true;

  while ((http.connected() || stream->available()) && received < MAX_IMAGE_BYTES &&
         (expectedBytes < 0 || received < (uint32_t)expectedBytes)) {
    const int available = stream->available();
    if (available > 0) {
      const size_t count = (size_t)min(available, (int)sizeof(buffer));
      const int readCount = stream->readBytes(buffer, count);
      if (readCount <= 0) break;
      if (output.write(buffer, (size_t)readCount) != (size_t)readCount) {
        writeOk = false;
        break;
      }
      received += (uint32_t)readCount;
      lastDataAt = millis();
    } else {
      if (millis() - lastDataAt > 15000) break;
      delay(1);
    }
  }

  http.end();
  output.flush();
  output.close();

  if (!writeOk || received == 0 || (expectedBytes >= 0 && received != (uint32_t)expectedBytes)) {
    statusText = "Image download incomplete";
    SD.remove(path);
    return false;
  }

  prefs.begin("vision", false);
  prefs.putString("cacheKey", key);
  prefs.end();
  statusText = "Image cached on SD";
  return true;
}

bool renderCloudJpeg(const String &key, const char *title, int16_t top, int16_t bottom) {
  if (key.isEmpty()) {
    statusText = "No image selected";
    return false;
  }
  drawHeader(title);
  showMessage("Loading JPEG from Cloud...", TFT_CYAN);

  if (!startSdBus()) {
    showMessage(statusText, TFT_RED);
    return false;
  }

  bool ok = downloadJpegToSd(key);
  if (!ok) {
    SD.end();
    restoreTouchBus();
    showMessage(statusText, TFT_RED);
    return false;
  }

  File imageFile = SD.open("/vision.tmp", FILE_READ);
  if (!imageFile) {
    statusText = "Cannot read SD cache";
    SD.end();
    restoreTouchBus();
    showMessage(statusText, TFT_RED);
    return false;
  }

  const uint32_t fileBytes = imageFile.size();
  if (!jpegDecoder.open(&imageFile, (int)fileBytes, jpegFileClose, jpegFileRead, jpegFileSeek, jpegDrawBlock)) {
    imageFile.close();
    SD.end();
    restoreTouchBus();
    statusText = "JPEG decode open failed";
    showMessage(statusText, TFT_RED);
    return false;
  }

  jpegDecoder.setMaxOutputSize(512); // 512 output pixels per callback, less RAM than the 2048 default
  if (jpegDecoder.getJPEGType() != JPEG_MODE_BASELINE) {
    jpegDecoder.close();
    imageFile.close();
    SD.end();
    restoreTouchBus();
    statusText = "Progressive JPEG not supported";
    showMessage(statusText, TFT_RED);
    return false;
  }

  const int imageWidth = jpegDecoder.getWidth();
  const int imageHeight = jpegDecoder.getHeight();
  int scaleOption = 0;
  int scale = 1;
  const int areaHeight = max(1, 240 - top - bottom);

  if (imageWidth > 320 || imageHeight > areaHeight) {
    if ((imageWidth / 2) <= 320 && (imageHeight / 2) <= areaHeight) {
      scaleOption = JPEG_SCALE_HALF; scale = 2;
    } else if ((imageWidth / 4) <= 320 && (imageHeight / 4) <= areaHeight) {
      scaleOption = JPEG_SCALE_QUARTER; scale = 4;
    } else {
      scaleOption = JPEG_SCALE_EIGHTH; scale = 8;
    }
  }

  const int scaledWidth = max(1, imageWidth / scale);
  const int scaledHeight = max(1, imageHeight / scale);
  const int x = (320 - scaledWidth) / 2;
  const int y = top + (areaHeight - scaledHeight) / 2;

  tft.fillRect(0, top, 320, areaHeight, TFT_BLACK);
  const uint32_t heapBefore = ESP.getFreeHeap();
  const bool oldSwapBytes = tft.getSwapBytes();
  tft.setSwapBytes(false);
  jpegDecoder.setPixelType(RGB565_BIG_ENDIAN);
  const bool decoded = jpegDecoder.decode(x, y, scaleOption) == 1;
  tft.setSwapBytes(oldSwapBytes);
  jpegDecoder.close();
  imageFile.close();
  SD.end();
  restoreTouchBus();

  Serial.printf("[JPEG] %dx%d scale=1/%d bytes=%lu heap=%lu->%lu\n",
    imageWidth, imageHeight, scale, (unsigned long)fileBytes,
    (unsigned long)heapBefore, (unsigned long)ESP.getFreeHeap());

  if (!decoded) {
    statusText = "JPEG decode failed (use baseline JPEG)";
    showMessage(statusText, TFT_RED);
    return false;
  }
  statusText = "JPEG rendered";
  return true;
}


bool requestJson(const String &path, const char *method, const String &body, DynamicJsonDocument &doc) {
  if (apiBase().isEmpty() || String(VISION_DEVICE_TOKEN).isEmpty()) {
    statusText = "Set API URL and device token";
    return false;
  }
  if (WiFi.status() != WL_CONNECTED) {
    statusText = "Wi-Fi disconnected";
    return false;
  }

  WiFiClientSecure tls;
  // Prototype only: replace setInsecure() with certificate validation before public release.
  if (!configureTls(tls)) return false;

  HTTPClient http;
  const String url = apiBase() + path;
  if (!http.begin(tls, url)) {
    statusText = "Could not start HTTPS";
    return false;
  }

  http.setTimeout(12000);
  http.addHeader("Authorization", String("Bearer ") + VISION_DEVICE_TOKEN);
  if (strcmp(method, "PUT") == 0) http.addHeader("Content-Type", "application/json");

  int code = -1;
  if (strcmp(method, "GET") == 0) code = http.GET();
  else if (strcmp(method, "PUT") == 0) code = http.PUT(body);
  else {
    statusText = "Unsupported HTTP method";
    http.end();
    return false;
  }

  if (code < 200 || code >= 300) {
    statusText = "Cloud HTTP " + String(code);
    http.end();
    return false;
  }

  DeserializationError error = deserializeJson(doc, http.getStream());
  http.end();
  if (error) {
    statusText = "Invalid Cloud response";
    return false;
  }
  return true;
}

bool connectWiFi() {
  if (String(VISION_WIFI_SSID).isEmpty()) {
    statusText = "Set Wi-Fi in secrets.h";
    return false;
  }

  WiFi.mode(WIFI_STA);
  WiFi.begin(VISION_WIFI_SSID, VISION_WIFI_PASSWORD);
  drawHeader("CONNECTING");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawCentreString("Connecting to Wi-Fi...", 160, 100, 2);

  const uint32_t started = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - started < 18000) {
    delay(250);
    tft.fillRect(30, 135, 260, 18, TFT_BLACK);
    tft.setTextColor(TFT_CYAN, TFT_BLACK);
    tft.drawCentreString(String("Please wait ") + String((millis() - started) / 1000) + "s", 160, 135, 2);
  }

  if (WiFi.status() == WL_CONNECTED) {
    statusText = "Wi-Fi connected";
    Serial.print("[WiFi] IP: ");
    Serial.println(WiFi.localIP());
    return true;
  }

  statusText = "Wi-Fi connection failed";
  return false;
}

void loadWallpaper() {
  DynamicJsonDocument doc(512);
  if (!requestJson("/api/wallpaper", "GET", "", doc)) return;
  wallpaperKey = doc["key"] | "";
  prefs.begin("vision", false);
  prefs.putString("wallpaper", wallpaperKey);
  prefs.end();
  statusText = wallpaperKey.isEmpty() ? "No wallpaper selected" : "Wallpaper setting loaded";
}

void fetchGallery() {
  busy = true;
  currentScreen = SCREEN_GALLERY;
  drawHeader("CLOUD GALLERY");
  showMessage("Loading images from Cloud...", TFT_CYAN);

  DynamicJsonDocument doc(3072);
  if (!requestJson("/api/gallery?limit=12&compact=1", "GET", "", doc)) {
    imageCount = 0;
    renderGallery();
    busy = false;
    return;
  }

  imageCount = 0;
  if (doc.overflowed()) {
    imageCount = 0;
    statusText = "Gallery response too large";
    renderGallery();
    busy = false;
    return;
  }

  JsonArray list = doc["images"].as<JsonArray>();
  for (JsonObject item : list) {
    if (imageCount >= MAX_IMAGES) break;
    images[imageCount].key = item["key"] | "";
    images[imageCount].name = item["originalName"] | "image";
    imageCount++;
  }
  selectedIndex = imageCount ? 0 : -1;
  statusText = "Gallery loaded: " + String(imageCount) + " images";
  renderGallery();
  busy = false;
}

void renderGallery() {
  drawHeader("CLOUD GALLERY");
  if (!imageCount) {
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.drawCentreString("No cloud images found", 160, 85, 2);
    tft.drawCentreString("Upload baseline JPEG images", 160, 112, 2);
    drawButton(10, 175, 145, 38, "HOME", 0x4208);
    drawButton(165, 175, 145, 38, "REFRESH", 0x041F);
    return;
  }

  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString(String(imageCount) + " images  |  Select an item", 10, 40, 1);
  const int start = max(0, min((int)selectedIndex - 2, (int)imageCount - 5));
  for (int row = 0; row < 5; row++) {
    const int index = start + row;
    if (index >= imageCount) break;
    const int y = 50 + row * ROW_H;
    const uint16_t bg = (index == selectedIndex) ? 0x203F : 0x1082;
    tft.fillRoundRect(8, y, 304, 25, 5, bg);
    tft.setTextColor(TFT_WHITE, bg);
    String name = images[index].name;
    if (name.length() > 31) name = name.substring(0, 28) + "...";
    tft.drawString(name, 15, y + 4, 2);
  }
  drawButton(4, 198, 58, 34, "HOME", 0x4208);
  drawButton(67, 198, 58, 34, "PREV", 0x18E3);
  drawButton(130, 198, 58, 34, "NEXT", 0x18E3);
  drawButton(193, 198, 58, 34, "VIEW", 0x4010);
  drawButton(256, 198, 60, 34, "SET", 0x03E0);
}


void renderMediaList() {
  drawHeader(browsingVideo ? "CLOUD VIDEOS" : "CLOUD MUSIC");
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString(String(mediaCount) + " cloud files", 10, 39, 1);
  if (!mediaCount) {
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawCentreString(browsingVideo ? "No cloud videos found" : "No cloud MP3 files found", 160, 88, 2);
    tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
    tft.drawCentreString("Upload media using Web Manager", 160, 112, 1);
  } else {
    const int start = max(0, min((int)mediaSelected - 2, (int)mediaCount - 5));
    for (int row = 0; row < 5; ++row) {
      const int index = start + row;
      if (index >= mediaCount) break;
      const int y = 51 + row * 27;
      const uint16_t bg = index == mediaSelected ? 0x203F : 0x1082;
      tft.fillRoundRect(7, y, 306, 24, 5, bg);
      tft.setTextColor(TFT_WHITE, bg);
      String label = mediaFiles[index].name;
      if (label.length() > 31) label = label.substring(0, 28) + "...";
      tft.drawString(label, 13, y + 4, 2);
    }
  }
  drawButton(4, 198, 72, 34, "BACK", 0x4208);
  drawButton(82, 198, 72, 34, "PREV", 0x18E3);
  drawButton(160, 198, 72, 34, "NEXT", 0x18E3);
  drawButton(238, 198, 78, 34, "CACHE", 0x041F);
}

bool cacheSelectedMedia() {
  if (mediaSelected < 0 || mediaSelected >= mediaCount) return false;
  if (WiFi.status() != WL_CONNECTED) { statusText = "Wi-Fi disconnected"; return false; }
  if (!startSdBus()) return false;
  const String folder = browsingVideo ? "/media/videos" : "/media/music";
  if (!SD.exists("/media")) SD.mkdir("/media");
  if (!SD.exists(folder)) SD.mkdir(folder);
  String safeName = mediaFiles[mediaSelected].name;
  safeName.replace("/", "_");
  safeName.replace("\\", "_");
  const String path = folder + "/" + safeName;
  const String tempPath = path + ".part";
  SD.remove(tempPath);
  File output = SD.open(tempPath, FILE_WRITE);
  if (!output) {
    statusText = "Cannot create cache file";
    SD.end(); restoreTouchBus(); return false;
  }

  WiFiClientSecure tls;
  if (!configureTls(tls)) return false;
  HTTPClient http;
  const String url = apiBase() + "/api/files/" + encodePathPart(mediaFiles[mediaSelected].key);
  if (!http.begin(tls, url)) {
    output.close(); SD.remove(tempPath); SD.end(); restoreTouchBus();
    statusText = "Cannot open Cloud media URL"; return false;
  }
  http.setTimeout(20000);
  http.addHeader("Authorization", String("Bearer ") + VISION_DEVICE_TOKEN);
  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    statusText = "Media HTTP " + String(code);
    http.end(); output.close(); SD.remove(tempPath); SD.end(); restoreTouchBus();
    return false;
  }
  const int expected = http.getSize();
  const uint32_t maxBytes = 25UL * 1024UL * 1024UL;
  if (expected <= 0 || (uint32_t)expected > maxBytes) {
    statusText = "Media size invalid or over 25 MB";
    http.end(); output.close(); SD.remove(tempPath); SD.end(); restoreTouchBus();
    return false;
  }

  Stream *stream = http.getStreamPtr();
  uint8_t buffer[DOWNLOAD_BUFFER_SIZE];
  uint32_t received = 0, lastDataAt = millis();
  bool writeOk = true;
  while ((http.connected() || stream->available()) && received < (uint32_t)expected) {
    const int available = stream->available();
    if (available > 0) {
      const size_t count = (size_t)min(available, (int)sizeof(buffer));
      const int n = stream->readBytes(buffer, count);
      if (n <= 0 || output.write(buffer, (size_t)n) != (size_t)n) { writeOk = false; break; }
      received += (uint32_t)n;
      lastDataAt = millis();
    } else {
      if (millis() - lastDataAt > 20000) break;
      delay(1);
    }
  }
  http.end(); output.flush(); output.close();
  const bool complete = writeOk && received == (uint32_t)expected;
  bool cached = false;
  if (complete) {
    SD.remove(path);
    if (!SD.rename(tempPath, path)) {
      statusText = "Cache rename failed";
      SD.remove(tempPath);
    } else {
      mediaFiles[mediaSelected].path = path;
      mediaFiles[mediaSelected].size = received;
      statusText = "Saved for offline use";
      cached = true;
    }
  } else {
    statusText = "Media download incomplete";
    SD.remove(tempPath);
  }
  SD.end(); restoreTouchBus();
  return cached;
}

bool scanOfflineMedia(bool video) {
  mediaCount = 0;
  mediaSelected = -1;
  if (!startSdBus()) return false;
  const String folder = video ? "/media/videos" : "/media/music";
  File directory = SD.open(folder);
  if (directory && directory.isDirectory()) {
    File entry = directory.openNextFile();
    while (entry && mediaCount < MAX_MEDIA_FILES) {
      if (!entry.isDirectory()) {
        String name = String(entry.name());
        String lower = name;
        lower.toLowerCase();
        const bool supported = video
          ? (lower.endsWith(".mjpeg") || lower.endsWith(".mjpg"))
          : lower.endsWith(".mp3");
        if (supported) {
          mediaFiles[mediaCount].name = name;
          mediaFiles[mediaCount].path = folder + "/" + name;
          mediaFiles[mediaCount].key = "";
          mediaFiles[mediaCount].size = (uint32_t)entry.size();
          ++mediaCount;
        }
      }
      entry.close();
      entry = directory.openNextFile();
    }
  }
  if (directory) directory.close();
  SD.end();
  restoreTouchBus();
  mediaSelected = mediaCount ? 0 : -1;
  return mediaCount > 0;
}

void fetchCloudMedia(bool video) {
  browsingVideo = video; mediaCount = 0; mediaSelected = -1;
  currentScreen = SCREEN_MEDIA_LIST;
  drawHeader(video ? "CLOUD VIDEOS" : "CLOUD MUSIC");
  showMessage("Loading Cloud library...", TFT_CYAN);
  DynamicJsonDocument doc(4096);
  const String endpoint = String("/api/media?type=") + (video ? "video" : "audio") + "&limit=16";
  if (!requestJson(endpoint, "GET", "", doc)) {
    const String cloudError = statusText;
    if (scanOfflineMedia(video)) {
      renderMediaList();
      showMessage("Offline SD library", TFT_YELLOW);
    } else {
      renderMediaList();
      showMessage(cloudError, TFT_RED);
    }
    return;
  }
  JsonArray files = doc["files"].as<JsonArray>();
  for (JsonObject item : files) {
    if (mediaCount >= MAX_MEDIA_FILES) break;
    mediaFiles[mediaCount].name = item["name"] | "media";
    mediaFiles[mediaCount].key = item["key"] | "";
    mediaFiles[mediaCount].size = item["size"] | 0;
    mediaFiles[mediaCount].path = "";
    if (!mediaFiles[mediaCount].key.isEmpty()) ++mediaCount;
  }
  mediaSelected = mediaCount ? 0 : -1;
  renderMediaList();
}

void renderMediaHome() {
  currentScreen = SCREEN_MEDIA;
  drawHeader("MEDIA CENTER");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawCentreString("LOCAL MEDIA LIBRARY", 160, 54, 2);
  drawButton(25, 82, 270, 38, "MUSIC  /  MP3", 0x041F);
  drawButton(25, 130, 270, 38, "VIDEO  /  MJPEG", 0x4010);
  drawButton(25, 184, 270, 36, "BACK TO HOME", 0x4208);
}

void renderHome() {
  currentScreen = SCREEN_HOME;
  drawHeader("MEDIA OS");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawCentreString("VISION MEDIA CENTER", 160, 57, 2);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.drawCentreString(WiFi.status() == WL_CONNECTED ? "Wi-Fi: Connected" : "Wi-Fi: Offline", 160, 76, 2);
  drawButton(25, 88, 270, 30, "CLOUD GALLERY", 0x041F);
  drawButton(25, 124, 270, 30, "MEDIA CENTER", 0x780F);
  drawButton(25, 160, 270, 30, "WALLPAPER", 0x4010);
  drawButton(25, 196, 270, 30, "REFRESH CLOUD", 0x4208);
}

void renderWallpaper() {
  currentScreen = SCREEN_WALLPAPER;
  if (wallpaperKey.isEmpty()) {
    drawHeader("WALLPAPER");
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawCentreString("No wallpaper selected", 160, 90, 2);
  } else {
    renderCloudJpeg(wallpaperKey, "WALLPAPER", 38, 42);
  }
  drawButton(25, 198, 270, 34, "BACK TO HOME", 0x4208);
}

void setSelectedWallpaper() {
  if (selectedIndex < 0 || selectedIndex >= imageCount) return;
  DynamicJsonDocument doc(1024);
  doc["key"] = images[selectedIndex].key;
  String body;
  serializeJson(doc, body);

  DynamicJsonDocument response(1024);
  if (!requestJson("/api/wallpaper", "PUT", body, response)) {
    showMessage(statusText, TFT_RED);
    return;
  }
  wallpaperKey = images[selectedIndex].key;
  prefs.begin("vision", false);
  prefs.putString("wallpaper", wallpaperKey);
  prefs.end();
  statusText = "Wallpaper saved to Cloud";
  renderWallpaper();
}

void handleTouch() {
  uint16_t x = 0, y = 0;
  if (!readTouch(x, y)) return;
  delay(130); // simple debounce for the first hardware prototype

  if (currentScreen == SCREEN_HOME) {
    if (y >= 88 && y < 118) fetchGallery();
    else if (y >= 124 && y < 154) renderMediaHome();
    else if (y >= 160 && y < 190) renderWallpaper();
    else if (y >= 196 && y < 226) {
      if (WiFi.status() != WL_CONNECTED) connectWiFi();
      loadWallpaper();
      renderHome();
    }
  } else if (currentScreen == SCREEN_MEDIA) {
    if (y >= 82 && y < 120) fetchCloudMedia(false);
    else if (y >= 130 && y < 168) fetchCloudMedia(true);
    else if (y >= 184 && y < 222) renderHome();
  } else if (currentScreen == SCREEN_MEDIA_LIST) {
    if (y >= 51 && y < 186 && mediaCount) {
      const int row = (y - 51) / 27;
      const int start = max(0, min((int)mediaSelected - 2, (int)mediaCount - 5));
      const int index = start + row;
      if (index >= 0 && index < mediaCount) mediaSelected = index;
      renderMediaList();
    } else if (y >= 198 && y <= 234) {
      if (x < 78) renderMediaHome();
      else if (x < 156 && mediaSelected > 0) { --mediaSelected; renderMediaList(); }
      else if (x < 234 && mediaSelected + 1 < mediaCount) { ++mediaSelected; renderMediaList(); }
      else if (x >= 238 && mediaSelected >= 0) {
        if (mediaFiles[mediaSelected].key.isEmpty()) {
          showMessage("Already stored on SD", TFT_GREEN);
        } else {
          const bool cached = cacheSelectedMedia();
          showMessage(cached ? "Saved to SD for offline use" : statusText, cached ? TFT_GREEN : TFT_RED);
        }
        delay(700);
        renderMediaList();
      }
    }
  } else if (currentScreen == SCREEN_GALLERY) {
    if (imageCount == 0 && y >= 175 && y <= 213) {
      if (x < 160) renderHome();
      else fetchGallery();
    } else if (y >= 50 && y < 194) {
      const int row = (y - 50) / ROW_H;
      const int start = max(0, min((int)selectedIndex - 2, (int)imageCount - 5));
      const int index = start + row;
      if (index >= 0 && index < imageCount) selectedIndex = index;
      renderGallery();
    } else if (y >= 198 && y <= 234) {
      if (x < 64) renderHome();
      else if (x < 127 && selectedIndex > 0) { selectedIndex--; renderGallery(); }
      else if (x < 190 && selectedIndex + 1 < imageCount) { selectedIndex++; renderGallery(); }
      else if (x < 253 && selectedIndex >= 0) {
        renderCloudJpeg(images[selectedIndex].key, "IMAGE PREVIEW", 38, 42);
        drawButton(25, 198, 270, 34, "BACK TO GALLERY", 0x4208);
        currentScreen = SCREEN_PREVIEW;
      }
      else if (x >= 256) setSelectedWallpaper();
    }
  } else if (currentScreen == SCREEN_PREVIEW && y >= 198) {
    renderGallery();
  } else if (currentScreen == SCREEN_WALLPAPER && y >= 198) {
    renderHome();
  }
}

void setup() {
  Serial.begin(115200);
  delay(250);
  Serial.println("\n[VISION] CYD boot");

  pinMode(21, OUTPUT);
  digitalWrite(21, HIGH);

  tft.init();
  tft.setRotation(1); // landscape 320x240 UI; touch calibration follows this rotation.
  tft.fillScreen(TFT_BLACK);

  // CYD XPT2046 uses a dedicated VSPI pin set, separate from TFT_eSPI.
  touchSPI.begin(25, 39, 32, 33); // SCK, MISO, MOSI, CS
  touch.begin(touchSPI);
  touch.setRotation(1); // match TFT landscape rotation
  Serial.println("[TOUCH] XPT2046 initialized on GPIO 25/39/32/33");

  bootLogLine = 0;
  const bool sdReady = runSdDiagnostics();
  if (!sdReady) statusText = "SD unavailable - cloud image cache disabled";
  delay(1200);

  prefs.begin("vision", true);
  wallpaperKey = prefs.getString("wallpaper", "");
  prefs.end();

  renderHome();
  connectWiFi();
  loadWallpaper();
  audioOutput = new AudioOutputI2S(0, AudioOutputI2S::INTERNAL_DAC);
  if (audioOutput) { audioOutput->SetOutputModeMono(true); audioOutput->SetGain(0.65f); }
  beginWebMedia();
  tft.fillRect(0, 76, 320, 14, TFT_BLACK);
  tft.setTextColor(TFT_GREEN, TFT_BLACK);
  tft.drawCentreString("WEB PLAYER: " + WiFi.localIP().toString(), 160, 78, 1);
  renderHome();
}

void loop() {
  handleWebMedia();
  handleTouch();
  static uint32_t lastReconnect = 0;
  if (WiFi.status() != WL_CONNECTED && !String(VISION_WIFI_SSID).isEmpty() &&
      millis() - lastReconnect >= 15000) {
    lastReconnect = millis();
    WiFi.reconnect();
  }
  static uint32_t lastStatus = 0;
  if (millis() - lastStatus > 10000) {
    lastStatus = millis();
    Serial.printf("[MEM] free=%u min=%u wifi=%d gallery=%u\n",
      (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap(), (int)WiFi.status(), (unsigned int)imageCount);
  }
  delay(15);
}
