#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <SPI.h>
#include <XPT2046_Touchscreen.h>
#include <TFT_eSPI.h>
#include <string.h>
#if __has_include("secrets.h")
  #include "secrets.h"
#else
  #define VISION_WIFI_SSID ""
  #define VISION_WIFI_PASSWORD ""
  #define VISION_API_URL ""
  #define VISION_DEVICE_TOKEN ""
#endif

// CYD ESP32-2432S028R: ILI9341 TFT + XPT2046 touch.
// TFT_eSPI pin/controller setup is supplied in platformio.ini build_flags.

TFT_eSPI tft = TFT_eSPI();
SPIClass touchSPI(VSPI);
XPT2046_Touchscreen touch(33, 36);
Preferences prefs;

static constexpr uint8_t MAX_IMAGES = 30;
static constexpr int16_t HEADER_H = 34;
static constexpr int16_t ROW_H = 28;

struct CloudImage {
  String key;
  String name;
  uint32_t size = 0;
};

CloudImage images[MAX_IMAGES];
uint8_t imageCount = 0;
int16_t selectedIndex = -1;
String wallpaperKey;
String statusText = "Starting...";
bool busy = false;

enum Screen : uint8_t { SCREEN_HOME, SCREEN_GALLERY, SCREEN_WALLPAPER, SCREEN_SETTINGS };
Screen currentScreen = SCREEN_HOME;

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

bool requestJson(const String &path, const char *method, const String &body, DynamicJsonDocument &doc) {
  if (WiFi.status() != WL_CONNECTED) {
    statusText = "Wi-Fi disconnected";
    return false;
  }

  WiFiClientSecure tls;
  // Prototype only: replace setInsecure() with certificate validation before public release.
  tls.setInsecure();

  HTTPClient http;
  const String url = apiBase() + path;
  if (!http.begin(tls, url)) {
    statusText = "Could not start HTTPS";
    return false;
  }

  http.setTimeout(12000);
  http.addHeader("Authorization", String("Bearer ") + VISION_DEVICE_TOKEN);
  if (method == "PUT") http.addHeader("Content-Type", "application/json");

  int code = -1;
  if (method == "GET") code = http.GET();
  else if (method == "PUT") code = http.PUT(body);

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
  DynamicJsonDocument doc(12288);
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

  DynamicJsonDocument doc(12288);
  if (!requestJson("/api/gallery", "GET", "", doc)) {
    imageCount = 0;
    renderGallery();
    busy = false;
    return;
  }

  imageCount = 0;
  JsonArray list = doc["images"].as<JsonArray>();
  for (JsonObject item : list) {
    if (imageCount >= MAX_IMAGES) break;
    const char *type = item["contentType"] | "";
    if (strncmp(type, "image/", 6) != 0) continue;
    images[imageCount].key = item["key"] | "";
    images[imageCount].name = item["originalName"] | "image";
    images[imageCount].size = item["size"] | 0;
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
    tft.drawCentreString("Upload JPG / PNG / WebP", 160, 112, 2);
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
    tft.fillRoundRect(8, y, 304, 32, 5, bg);
    tft.setTextColor(TFT_WHITE, bg);
    String name = images[index].name;
    if (name.length() > 31) name = name.substring(0, 28) + "...";
    tft.drawString(name, 15, y + 6, 2);
  }
  drawButton(8, 198, 70, 34, "HOME", 0x4208);
  drawButton(85, 198, 70, 34, "PREV", 0x18E3);
  drawButton(162, 198, 70, 34, "NEXT", 0x18E3);
  drawButton(239, 198, 73, 34, "SET", 0x03E0);
}

void renderHome() {
  currentScreen = SCREEN_HOME;
  drawHeader("MEDIA OS");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawCentreString("VISION MEDIA CENTER", 160, 57, 2);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.drawCentreString(WiFi.status() == WL_CONNECTED ? "Wi-Fi: Connected" : "Wi-Fi: Offline", 160, 85, 2);
  drawButton(25, 91, 270, 38, "CLOUD GALLERY", 0x041F);
  drawButton(25, 137, 270, 38, "WALLPAPER", 0x4010);
  drawButton(25, 183, 270, 38, "REFRESH CLOUD", 0x4208);
  tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
  tft.drawCentreString("CYD 2.8  |  320 x 240", 160, 226, 1);
}

void renderWallpaper() {
  currentScreen = SCREEN_WALLPAPER;
  drawHeader("WALLPAPER");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  if (wallpaperKey.isEmpty()) {
    tft.drawCentreString("No wallpaper selected", 160, 90, 2);
  } else {
    tft.drawCentreString("Cloud wallpaper selected", 160, 68, 2);
    tft.setTextColor(TFT_CYAN, TFT_BLACK);
    String key = wallpaperKey;
    if (key.length() > 38) key = key.substring(0, 35) + "...";
    tft.drawCentreString(key, 160, 105, 1);
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.drawCentreString("Image rendering is the next module", 160, 145, 2);
  }
  drawButton(25, 190, 270, 38, "BACK TO HOME", 0x4208);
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
  renderGallery();
  showMessage("Wallpaper saved!", TFT_GREEN);
}

void handleTouch() {
  uint16_t x = 0, y = 0;
  if (!readTouch(x, y)) return;
  delay(130); // simple debounce for the first hardware prototype

  if (currentScreen == SCREEN_HOME) {
    if (y >= 91 && y < 129) fetchGallery();
    else if (y >= 137 && y < 175) renderWallpaper();
    else if (y >= 183 && y < 221) {
      if (WiFi.status() != WL_CONNECTED) connectWiFi();
      loadWallpaper();
      renderHome();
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
      if (x < 82) renderHome();
      else if (x < 159 && selectedIndex > 0) { selectedIndex--; renderGallery(); }
      else if (x < 236 && selectedIndex + 1 < imageCount) { selectedIndex++; renderGallery(); }
      else if (x >= 239) setSelectedWallpaper();
    }
  } else if (currentScreen == SCREEN_WALLPAPER && y >= 190) {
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

  prefs.begin("vision", true);
  wallpaperKey = prefs.getString("wallpaper", "");
  prefs.end();

  renderHome();
  connectWiFi();
  loadWallpaper();
  renderHome();
}

void loop() {
  handleTouch();
  static uint32_t lastStatus = 0;
  if (millis() - lastStatus > 10000) {
    lastStatus = millis();
    Serial.printf("[MEM] free=%u min=%u wifi=%d gallery=%u\n",
      ESP.getFreeHeap(), ESP.getMinFreeHeap(), WiFi.status(), imageCount);
  }
  delay(15);
}
