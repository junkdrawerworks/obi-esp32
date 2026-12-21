// T2 Pull-ups - Cellmate hardware test 2.
// Run with the resistors and wires soldered, and the battery NOT connected.
// Serial monitor 115200. Press the XIAO's R button to run it again.
#include "config.h"

static bool highWithPulldown(int pin) {
  pinMode(pin, INPUT_PULLDOWN);       // ~45k to GND: only a real 4.7k pull-up wins against it
  delay(5);
  bool h = digitalRead(pin);
  pinMode(pin, INPUT);
  return h;
}

// Drive one pin low and check the other stays high (no solder bridge between them).
static bool notShorted(int driven, int other) {
  pinMode(driven, OUTPUT);
  digitalWrite(driven, LOW);
  delay(5);
  bool ok = digitalRead(other);
  pinMode(driven, INPUT);
  return ok;
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  delay(200);
  Serial.println();
  Serial.println("T2 Pull-ups (battery not connected)");
  bool d1 = highWithPulldown(PIN_DATA);
  bool d2 = highWithPulldown(PIN_ENABLE);
  Serial.printf("D1 (data):   %s\n", d1 ? "HIGH - 4.7k pull-up present" : "LOW");
  Serial.printf("D2 (enable): %s\n", d2 ? "HIGH - 4.7k pull-up present" : "LOW");
  bool apart = d1 && d2 && notShorted(PIN_DATA, PIN_ENABLE) && notShorted(PIN_ENABLE, PIN_DATA);
  Serial.printf("D1 to D2 short check: %s\n", apart ? "OK" : (d1 && d2 ? "SHORTED" : "skipped"));
  if (!d1) { Serial.println("T2 FAIL: D1 reads LOW. R1 (D1 to 3V3) is missing or a joint is dry, or the D1 ribbon wire touches GND (steps 4.3 and 4.4)."); return; }
  if (!d2) { Serial.println("T2 FAIL: D2 reads LOW. R2 (D2 to 3V3) is missing or a joint is dry, or the D2 ribbon wire touches GND (steps 4.3 and 4.5)."); return; }
  if (!apart) { Serial.println("T2 FAIL: D1 and D2 are joined. Look for a solder bridge between the D1 and D2 pads or the two resistor legs (steps 4.3 to 4.5)."); return; }
  Serial.println("T2 PASS");
}

void loop() {}
