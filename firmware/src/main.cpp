#include <Arduino.h>

// Stage 01 bring-up only. Display, touch, audio, Wi-Fi and media modules
// will be added after the exact board/pinout is confirmed.

static void printSystemStatus() {
  Serial.println();
  Serial.println("VANTERION VISION");
  Serial.printf("Chip: %s\n", ESP.getChipModel());
  Serial.printf("CPU: %u MHz\n", ESP.getCpuFreqMHz());
  Serial.printf("Free heap: %u bytes\n", ESP.getFreeHeap());
  Serial.printf("Minimum free heap: %u bytes\n", ESP.getMinFreeHeap());
}

void setup() {
  Serial.begin(115200);
  delay(300);
  printSystemStatus();
  Serial.println("Stage 01 firmware scaffold ready.");
}

void loop() {
  static uint32_t lastReport = 0;
  if (millis() - lastReport >= 5000) {
    lastReport = millis();
    Serial.printf("[MEM] free=%u min=%u\n", ESP.getFreeHeap(), ESP.getMinFreeHeap());
  }
  delay(20);
}
