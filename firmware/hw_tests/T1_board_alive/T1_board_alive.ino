// T1 Board alive - Cellmate hardware test 1.
// Upload to the bare XIAO ESP32-C3 (nothing soldered yet). Serial monitor 115200.
#include <WiFi.h>

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  delay(200);
  Serial.println();
  Serial.println("T1 Board alive");
  Serial.printf("Chip: %s rev %d, %lu MHz, %lu KB flash\n", ESP.getChipModel(), ESP.getChipRevision(),
                (unsigned long)ESP.getCpuFreqMHz(), (unsigned long)(ESP.getFlashChipSize() / 1024));
  Serial.printf("MAC: %s\n", WiFi.macAddress().c_str());
  if (String(ESP.getChipModel()) != "ESP32-C3") {
    Serial.println("T1 FAIL: this isn't an ESP32-C3. Pick board XIAO_ESP32C3 and use the XIAO ESP32-C3.");
    return;
  }
  WiFi.mode(WIFI_STA);
  int n = WiFi.scanNetworks();
  Serial.printf("Wi-Fi scan: %d networks\n", n);
  if (n <= 0) {
    Serial.println("T1 FAIL: radio sees no networks. Clip the antenna onto the U.FL socket (step 3.1).");
    return;
  }
  Serial.println("T1 PASS");
}

void loop() {}
