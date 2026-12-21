// T3 Battery link - Cellmate hardware test 3.
// Run with everything wired and a charged battery seated. Serial monitor 115200.
// Press the XIAO's R button to run it again.
#include "config.h"
#include "lxt_decode.h"
#include "makita_bus.h"
#include "battery.h"

// Presence check with the two signal pins given at run time, used to spot
// swapped wires. The "enable" pin is only released (its 4.7k pull-up takes it
// high), so neither pin is ever driven high into the battery.
// Slow digitalRead/pinMode timing is fine for a presence pulse.
static bool presenceOn(int dataPin, int enablePin) {
  pinMode(enablePin, INPUT);
  pinMode(dataPin, INPUT);
  delay(ENABLE_SETTLE_MS);
  bool present = false;
  if (digitalRead(dataPin)) {
    pinMode(dataPin, OUTPUT); digitalWrite(dataPin, LOW);
    delayMicroseconds(750);
    pinMode(dataPin, INPUT);
    uint32_t t0 = micros();
    while (micros() - t0 < 300) if (!digitalRead(dataPin)) { present = true; break; }
  }
  delay(2);
  return present;
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  delay(200);
  Serial.println();
  Serial.println("T3 Battery link");
  pinMode(PIN_DATA, INPUT);
  bool idle = digitalRead(PIN_DATA);
  Serial.printf("Data line idle: %s\n", idle ? "HIGH" : "LOW");
  if (!idle) { Serial.println("T3 FAIL: data line held LOW with the battery seated. Check the wire on D1 rings to contact 2, not to the GND spade (step 4.3)."); return; }

  bool normal = presenceOn(PIN_DATA, PIN_ENABLE);
  Serial.printf("Presence pulse (D1 data, D2 enable): %s\n", normal ? "yes" : "no");
  if (!normal) {
    bool swapped = presenceOn(PIN_ENABLE, PIN_DATA);
    Serial.printf("Presence pulse (wires swapped):      %s\n", swapped ? "yes" : "no");
    if (swapped) { Serial.println("T3 FAIL: the battery answers with the signal wires swapped. Swap the two ribbon wires on D1 and D2 (step 4.3)."); return; }
    Serial.println("T3 FAIL: no answer. Check the GND spade is in the battery's minus slot, the yellow block is pressed flat, and the wires on D1 and D2 ring to contacts 2 and 6 (steps 4.3, 5.2 and 5.4).");
    return;
  }

  bus::begin();
  Reading r;
  if (!battery::readInfo(r)) { Serial.println("T3 FAIL: the battery is present but two info reads did not agree. Reseat the battery and run T3 again; if it repeats, leave a comment with this output."); return; }
  char rom[17]; lxt::romHex(r.info.romId, rom);
  Serial.printf("ROM ID: %s\n", rom);
  Serial.print("Message:");
  for (int i = 0; i < 32; i++) Serial.printf(" %02X", r.info.msg[i]);
  Serial.println();
  battery::readModel(r);
  Serial.printf("Model: %s\n", r.model);
  if (!battery::readLive(r)) { Serial.println("T3 FAIL: info read fine but the cell voltages did not. Run T3 again; if it repeats, leave a comment with this output."); return; }
  Serial.printf("Pack: %.3f V   Cells: %.3f %.3f %.3f %.3f %.3f V\n", r.live.packmV / 1000.0f,
                r.live.cellmV[0] / 1000.0f, r.live.cellmV[1] / 1000.0f, r.live.cellmV[2] / 1000.0f,
                r.live.cellmV[3] / 1000.0f, r.live.cellmV[4] / 1000.0f);
  for (int i = 0; i < 5; i++) {
    if (r.live.cellmV[i] < 2000 || r.live.cellmV[i] > 4400) {
      Serial.println("T3 FAIL: a cell voltage is outside 2.0-4.4 V, so the reply was misread or the pack is in trouble. Leave a comment with this output.");
      return;
    }
  }
  Serial.println("T3 PASS");
}

void loop() {}
