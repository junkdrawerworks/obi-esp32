// Cellmate - Makita LXT 18V battery reader for the ESP32-C3.
//
// Reads model, charge count, lock state, cell voltages and temperatures from a
// Makita LXT pack over its one-wire link, shows them on a phone page, keeps a
// history of every pack it has read, and can run the LED test and clear the
// error lock (with a guard). The USB serial port still speaks the upstream
// OBI bridge protocol, so the official OBI-1 web tool works over USB too.
//
// Built on appositeit/obi-esp32 (MIT) and mnh-jansson/open-battery-information.
// Board: XIAO_ESP32C3 (or any ESP32-C3), Tools > USB CDC On Boot: Enabled.

#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <Preferences.h>
#include "config.h"
#include "lxt_decode.h"
#include "makita_bus.h"
#include "battery.h"
#include "fleet.h"
#include "ledger.h"
#include "web_page.h"

WebServer server(80);
DNSServer dns;
Preferences wifiPrefs;
bool apMode = false;
String apName;
Reading lastRead;

// ---------------------------------------------------------------------------
// JSON helpers (small enough not to need a library)
// ---------------------------------------------------------------------------
static void jsonStr(String &o, const char *s) {
  o += '"';
  for (; *s; s++) {
    char c = *s;
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if ((uint8_t)c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
    else o += c;
  }
  o += '"';
}
static void kv(String &o, const char *k, const char *v, bool comma = true) { if (comma) o += ','; jsonStr(o, k); o += ':'; jsonStr(o, v); }
static void kvRaw(String &o, const char *k, const String &v, bool comma = true) { if (comma) o += ','; jsonStr(o, k); o += ':'; o += v; }
static String num(float v, int dp) { return String(v, dp); }

static String readingJson(const Reading &r) {
  String o = "{";
  kvRaw(o, "ok", r.ok ? "true" : "false", false);
  kv(o, "error", r.error);
  kvRaw(o, "presence", r.presence ? "true" : "false");
  if (r.ok) {
    char rom[17]; lxt::romHex(r.info.romId, rom);
    char label[24]; fleet::labelFor(r.info.romId, label, sizeof label);
    char msg[32 * 3 + 1]; msg[0] = 0;
    for (int i = 0; i < 32; i++) { char b[4]; snprintf(b, sizeof b, i ? " %02X" : "%02X", r.info.msg[i]); strcat(msg, b); }
    char date[16]; snprintf(date, sizeof date, "20%02u-%02u-%02u", r.info.mfgYear, r.info.mfgMonth, r.info.mfgDay);
    char status[8]; snprintf(status, sizeof status, "0x%02X", r.info.statusCode);
    kv(o, "model", r.model);
    kvRaw(o, "f0513", r.f0513 ? "true" : "false");
    kv(o, "label", label);
    kv(o, "romId", rom);
    kv(o, "msg", msg);
    kvRaw(o, "chargeCount", String(r.info.chargeCount));
    kvRaw(o, "locked", r.info.locked ? "true" : "false");
    kv(o, "statusCode", status);
    kv(o, "mfgDate", date);
    kvRaw(o, "capacityAh", num(r.info.capacityTenths / 10.0f, 1));
    kvRaw(o, "batteryType", String(r.info.batteryType));
    String live = "{";
    kvRaw(live, "ok", r.liveOk ? "true" : "false", false);
    if (r.liveOk) {
      kvRaw(live, "packV", num(r.live.packmV / 1000.0f, 3));
      String cells = "[";
      for (int i = 0; i < 5; i++) { if (i) cells += ','; cells += num(r.live.cellmV[i] / 1000.0f, 3); }
      cells += "]";
      kvRaw(live, "cells", cells);
      kvRaw(live, "spreadmV", String(r.live.diffmV));
      kvRaw(live, "tempCell", num(r.live.tempCellCx100 / 100.0f, 2));
      kvRaw(live, "tempFet", r.live.hasFetTemp ? num(r.live.tempFetCx100 / 100.0f, 2) : String("null"));
    }
    live += "}";
    kvRaw(o, "live", live);
    kv(o, "verdict", r.liveOk ? lxt::verdictName(r.verdict) : "none");
    kvRaw(o, "clearSafe", (r.liveOk && lxt::clearLooksSafe(r.live)) ? "true" : "false");
  }
  kv(o, "packrat", ledger::last.c_str());
  kvRaw(o, "tookMs", String(r.tookMs));
  o += "}";
  return o;
}

// ---------------------------------------------------------------------------
// Battery actions shared by the web page and the serial commands
// ---------------------------------------------------------------------------
static void doRead() {
  battery::read(lastRead);
  if (lastRead.ok) {
    fleet::record(lastRead);
    char label[24]; fleet::labelFor(lastRead.info.romId, label, sizeof label);
    ledger::keep(lastRead, label);   // v2.1: Packrat's history; loop() sends it, so the reply doesn't wait
  }
}

static void printReading(const Reading &r) {
  if (!r.ok) { Serial.printf("Read failed: %s\n", r.error); return; }
  char rom[17]; lxt::romHex(r.info.romId, rom);
  Serial.printf("Model: %s%s   Type: %u\n", r.model, r.f0513 ? " (F0513, diagnostics only)" : "", r.info.batteryType);
  Serial.printf("ROM ID: %s\n", rom);
  Serial.printf("Made: 20%02u-%02u-%02u   Capacity: %.1f Ah   Charge count: %u\n",
                r.info.mfgYear, r.info.mfgMonth, r.info.mfgDay, r.info.capacityTenths / 10.0f, r.info.chargeCount);
  Serial.printf("State: %s   Status code: 0x%02X\n", r.info.locked ? "LOCKED" : "UNLOCKED", r.info.statusCode);
  if (r.liveOk) {
    Serial.printf("Pack: %.3f V   Cells: %.3f %.3f %.3f %.3f %.3f V   Spread: %u mV\n", r.live.packmV / 1000.0f,
                  r.live.cellmV[0] / 1000.0f, r.live.cellmV[1] / 1000.0f, r.live.cellmV[2] / 1000.0f,
                  r.live.cellmV[3] / 1000.0f, r.live.cellmV[4] / 1000.0f, r.live.diffmV);
    if (r.live.hasFetTemp)
      Serial.printf("Temps: cell %.1f C, FET %.1f C\n", r.live.tempCellCx100 / 100.0f, r.live.tempFetCx100 / 100.0f);
    else
      Serial.printf("Temps: cell %.1f C\n", r.live.tempCellCx100 / 100.0f);
    Serial.printf("Verdict: %s\n", lxt::verdictName(r.verdict));
  } else {
    Serial.printf("Voltages: %s\n", r.error);
  }
  Serial.printf("Read in %lu ms\n", (unsigned long)r.tookMs);
}

// Clear errors with the guard. Returns a message; fills ok.
static String doClear(bool force, bool &ok) {
  ok = false;
  battery::read(lastRead);
  if (!lastRead.ok) return String("No battery answering. Nothing cleared.");
  if (lastRead.f0513) return String("Older (F0513) pack: clearing isn't supported. Nothing cleared.");
  if (!lastRead.liveOk && !force) return String("Couldn't read the cell voltages, so the guard can't check them. Nothing cleared.");
  if (lastRead.liveOk && !lxt::clearLooksSafe(lastRead.live) && !force)
    return String("Refused: cells look unhealthy (") + String(lxt::minCell(lastRead.live) / 1000.0f, 3) +
           " V lowest, " + String(lastRead.live.diffmV) + " mV spread). Nothing cleared.";
  bool sent = battery::clearErrors();
  bool wasLocked = lastRead.info.locked;
  battery::read(lastRead);
  if (lastRead.ok) fleet::record(lastRead);
  if (!sent) return String("The battery didn't answer the clear command.");
  ok = true;
  if (!lastRead.ok) return String("Clear sent, but the re-read failed. Read again.");
  if (lastRead.info.locked) return String("Clear sent, but the pack still reports LOCKED.");
  return String(wasLocked ? "Cleared: the pack now reports UNLOCKED." : "Clear sent; the pack reports UNLOCKED.");
}

// ---------------------------------------------------------------------------
// Web server
// ---------------------------------------------------------------------------
static void sendJson(const String &s, int code = 200) { server.send(code, "application/json", s); }

static bool parseRom(const String &hex, uint8_t *rom) {
  if (hex.length() != 16) return false;
  for (int i = 0; i < 8; i++) rom[i] = (uint8_t)strtoul(hex.substring(2 * i, 2 * i + 2).c_str(), nullptr, 16);
  return true;
}

static void handleRead() { doRead(); sendJson(readingJson(lastRead)); }

static void handleLeds() {
  bool on = server.arg("on") == "1";
  if (lastRead.ok && lastRead.f0513) { sendJson("{\"ok\":false,\"error\":\"Not supported on older (F0513) packs\"}"); return; }
  bool ok = battery::ledTest(on);
  sendJson(ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"No answer from the battery\"}");
}

static void handleClear() {
  bool ok;
  String m = doClear(server.arg("force") == "1", ok);
  String o = "{";
  kvRaw(o, "ok", ok ? "true" : "false", false);
  kv(o, "message", m.c_str());
  kvRaw(o, "read", readingJson(lastRead));
  o += "}";
  sendJson(o);
}

static void handleFleet() {
  fleet::begin();
  String o = "{\"batteries\":[";
  bool first = true;
  fleet::Entry e;
  for (int i = 0; i < FLEET_SLOTS; i++) {
    if (!fleet::load(i, e)) continue;
    char rom[17]; lxt::romHex(e.romId, rom);
    char status[8]; snprintf(status, sizeof status, "0x%02X", e.statusCode);
    String b = "{";
    kv(b, "romId", rom, false);
    kv(b, "model", e.model);
    kv(b, "label", e.label);
    kvRaw(b, "firstCount", String(e.firstCount));
    kvRaw(b, "lastCount", String(e.lastCount));
    kvRaw(b, "capacityAh", num(e.capacityTenths / 10.0f, 1));
    kvRaw(b, "locked", e.locked ? "true" : "false");
    kv(b, "statusCode", status);
    kv(b, "verdict", e.verdict == 255 ? "none" : lxt::verdictName((lxt::Verdict)e.verdict));
    kvRaw(b, "packV", num(e.packmV / 1000.0f, 3));
    kvRaw(b, "spreadmV", String(e.diffmV));
    kvRaw(b, "firstSeen", String(e.firstSeen));
    kvRaw(b, "lastSeen", String(e.lastSeen));
    kvRaw(b, "reads", String(e.readCount));
    b += "}";
    if (!first) o += ',';
    o += b; first = false;
  }
  o += "]}";
  sendJson(o);
}

static void handleLabel() {
  uint8_t rom[8];
  if (!parseRom(server.arg("rom"), rom)) { sendJson("{\"ok\":false}", 400); return; }
  sendJson(fleet::setLabel(rom, server.arg("label").c_str()) ? "{\"ok\":true}" : "{\"ok\":false}");
}

static void handleForget() {
  uint8_t rom[8];
  if (!parseRom(server.arg("rom"), rom)) { sendJson("{\"ok\":false}", 400); return; }
  sendJson(fleet::forget(rom) ? "{\"ok\":true}" : "{\"ok\":false}");
}

static void handleStatus() {
  String o = "{";
  kv(o, "version", CELLMATE_VERSION_STR, false);
  kv(o, "mode", apMode ? "ap" : "sta");
  kv(o, "ip", (apMode ? WiFi.softAPIP() : WiFi.localIP()).toString().c_str());
  kv(o, "ssid", apMode ? "" : WiFi.SSID().c_str());
  kv(o, "ap", apMode ? apName.c_str() : "");
  kvRaw(o, "rssi", String(apMode ? 0 : WiFi.RSSI()));
  kvRaw(o, "fleet", String(fleet::count()));
  kv(o, "packrat", ledger::last.c_str());
  kvRaw(o, "packratWaiting", ledger::pending.length() ? "true" : "false");
  kvRaw(o, "ledgerKey", ledger::hasKey() ? "true" : "false");
  o += "}";
  sendJson(o);
}

// v2.1: the ledger address and key for Packrat (a blank field keeps what's saved)
static void handleLedger() {
  ledger::save(server.arg("url"), server.arg("key"));
  sendJson(String("{\"ok\":true,\"packrat\":\"") + ledger::last + "\"}");
}

static void handleScan() {
  int n = WiFi.scanNetworks();
  String o = "{\"networks\":[";
  int shown = 0;
  for (int i = 0; i < n && shown < 20; i++) {
    if (WiFi.SSID(i).length() == 0) continue;
    if (shown++) o += ',';
    String e = "{"; kv(e, "ssid", WiFi.SSID(i).c_str(), false); kvRaw(e, "rssi", String(WiFi.RSSI(i))); e += "}";
    o += e;
  }
  o += "]}";
  WiFi.scanDelete();
  sendJson(o);
}

static void restartSoon() { server.client().stop(); delay(300); ESP.restart(); }

static void handleWifiSave() {
  String ssid = server.arg("ssid"), pass = server.arg("pass");
  if (ssid.length() == 0 || ssid.length() > 32) { sendJson("{\"ok\":false}", 400); return; }
  wifiPrefs.putString("ssid", ssid);
  wifiPrefs.putString("pass", pass);
  sendJson("{\"ok\":true}");
  Serial.printf("Wi-Fi: saved %s, restarting\n", ssid.c_str());
  restartSoon();
}

static void handleWifiForget() {
  wifiPrefs.remove("ssid"); wifiPrefs.remove("pass");
  sendJson("{\"ok\":true}");
  Serial.println("Wi-Fi: forgot the saved network, restarting");
  restartSoon();
}

static void handleNotFound() {
  if (apMode) {   // captive portal: send every stray request to the page
    server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
    server.send(302, "text/plain", "");
  } else {
    server.send(404, "text/plain", "Not found");
  }
}

static void setupWeb() {
  server.on("/", HTTP_GET, [] { server.send_P(200, "text/html", INDEX_HTML); });
  server.on("/api/read", HTTP_GET, handleRead);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/fleet", HTTP_GET, handleFleet);
  server.on("/api/wifi/scan", HTTP_GET, handleScan);
  // Anything that changes the battery or settings is POST only, so a link
  // preview or page prefetch can't trigger it.
  server.on("/api/leds", HTTP_POST, handleLeds);
  server.on("/api/clear", HTTP_POST, handleClear);
  server.on("/api/label", HTTP_POST, handleLabel);
  server.on("/api/forget", HTTP_POST, handleForget);
  server.on("/api/wifi", HTTP_POST, handleWifiSave);
  server.on("/api/wifi/forget", HTTP_POST, handleWifiForget);
  server.on("/api/ledger", HTTP_POST, handleLedger);
  server.onNotFound(handleNotFound);
  server.begin();
}

// ---------------------------------------------------------------------------
// Wi-Fi: join the saved network, or run a setup hotspot
// ---------------------------------------------------------------------------
static void startWifi() {
  wifiPrefs.begin("wifi", false);
  String ssid = wifiPrefs.getString("ssid", "");
  String pass = wifiPrefs.getString("pass", "");
  uint8_t mac[6]; WiFi.macAddress(mac);
  char suffix[8]; snprintf(suffix, sizeof suffix, "%02X%02X", mac[4], mac[5]);
  apName = String(AP_SSID_PREFIX) + suffix;

  if (ssid.length()) {
    Serial.printf("Wi-Fi: joining %s ...\n", ssid.c_str());
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(HOSTNAME);
    WiFi.begin(ssid.c_str(), pass.c_str());
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_CONNECT_MS) delay(200);
    if (WiFi.status() == WL_CONNECTED) {
      apMode = false;
      Serial.printf("Wi-Fi: connected, IP %s, http://%s.local\n", WiFi.localIP().toString().c_str(), HOSTNAME);
      configTime(0, 0, "pool.ntp.org", "time.google.com");   // UTC; the page shows "x days ago"
      return;
    }
    Serial.printf("Wi-Fi: could not join %s\n", ssid.c_str());
  } else {
    Serial.println("Wi-Fi: no saved network");
  }
  apMode = true;
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(apName.c_str(), AP_PASSWORD);
  delay(100);
  dns.start(53, "*", WiFi.softAPIP());
  Serial.printf("Hotspot: %s, password %s, open http://%s\n", apName.c_str(), AP_PASSWORD, WiFi.softAPIP().toString().c_str());
}

static void setupOta() {
  ArduinoOTA.setHostname(HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.begin();
}

// ---------------------------------------------------------------------------
// USB serial: OBI bridge packets (start byte 0x01) or typed text commands
// ---------------------------------------------------------------------------
static int readByteTimeout(uint32_t ms) {
  uint32_t t0 = millis();
  while (!Serial.available()) { if (millis() - t0 > ms) return -1; delay(1); }
  return Serial.read();
}

// One OBI bridge packet: [0x01][len][rsp_len][cmd][data...] -> [cmd][rsp_len][rsp...]
// Same behaviour as upstream ArduinoOBI, so the official OBI-1 web tool works.
static void obiPacket() {
  int len = readByteTimeout(200), rspLen = readByteTimeout(200), cmd = readByteTimeout(200);
  if (len < 0 || rspLen < 0 || cmd < 0) return;
  static uint8_t data[256];
  static uint8_t rsp[2 + 8 + 256];
  for (int i = 0; i < len; i++) { int b = readByteTimeout(200); if (b < 0) return; data[i] = (uint8_t)b; }
  memset(rsp, 0, sizeof rsp);
  bus::setEnable(true);
  delay(ENABLE_SETTLE_MS);
  switch (cmd) {
    case 0x01:
      rsp[2] = CELLMATE_VERSION_MAJOR; rsp[3] = CELLMATE_VERSION_MINOR; rsp[4] = CELLMATE_VERSION_PATCH;
      break;
    case 0x31:
    case 0x32: {
      uint8_t first, second;
      bus::f0513Read((uint8_t)cmd, first, second);
      rsp[3] = first; rsp[2] = second;
      break;
    }
    case 0x33: bus::cmd33(data, (uint8_t)len, &rsp[2], (uint8_t)rspLen); break;
    case 0xCC: bus::cmdCC(data, (uint8_t)len, &rsp[2], (uint8_t)rspLen); break;
    default: rspLen = 0; break;
  }
  rsp[0] = (uint8_t)cmd;
  rsp[1] = (uint8_t)rspLen;
  Serial.write(rsp, rspLen + 2);
  bus::setEnable(false);
}

static void printHelp() {
  Serial.println("Commands: read, status, fleet, leds on, leds off, clear, clear force, wifi forget, reboot");
}

static void printStatus() {
  Serial.printf("Cellmate %s  data GPIO%d (XIAO D1)  enable GPIO%d (XIAO D2)\n", CELLMATE_VERSION_STR, PIN_DATA, PIN_ENABLE);
  Serial.printf("Data line idle: %s\n", bus::idleLevel() ? "HIGH (pull-up OK)" : "LOW - check the 4.7k pull-up from D1 to 3V3");
  if (apMode) Serial.printf("Wi-Fi: hotspot %s at http://%s\n", apName.c_str(), WiFi.softAPIP().toString().c_str());
  else Serial.printf("Wi-Fi: %s, IP %s, signal %d dBm\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
  Serial.printf("Batteries remembered: %d\n", fleet::count());
}

static void textCommand(String line) {
  line.trim();
  if (line.length() == 0) return;
  if (line == "help" || line == "?") printHelp();
  else if (line == "read") { Serial.println("Reading..."); doRead(); printReading(lastRead); }
  else if (line == "status") printStatus();
  else if (line == "fleet") {
    fleet::begin(); fleet::Entry e; int n = 0;
    for (int i = 0; i < FLEET_SLOTS; i++) if (fleet::load(i, e)) {
      char rom[17]; lxt::romHex(e.romId, rom);
      Serial.printf("%s  %-8s %-16s %.1f Ah  cycles %u -> %u  spread %u mV\n", rom, e.model, e.label,
                    e.capacityTenths / 10.0f, e.firstCount, e.lastCount, e.diffmV);
      n++;
    }
    Serial.printf("%d batteries remembered\n", n);
  }
  else if (line == "leds on" || line == "leds off") {
    bool ok = battery::ledTest(line == "leds on");
    Serial.println(ok ? "LED test command sent" : "No answer from the battery");
  }
  else if (line == "clear" || line == "clear force") {
    bool ok; String m = doClear(line == "clear force", ok);
    Serial.println(m);
  }
  else if (line == "wifi forget") { wifiPrefs.remove("ssid"); wifiPrefs.remove("pass"); Serial.println("Wi-Fi: forgot the saved network, restarting"); delay(300); ESP.restart(); }
  else if (line == "reboot") ESP.restart();
  else { Serial.printf("Unknown command: %s\n", line.c_str()); printHelp(); }
}

static String textBuf;

static void pollSerial() {
  while (Serial.available()) {
    int c = Serial.peek();
    if (c == 0x01 && textBuf.length() == 0) { Serial.read(); obiPacket(); continue; }
    c = Serial.read();
    if (c == '\n' || c == '\r') { String l = textBuf; textBuf = ""; textCommand(l); }
    else if (textBuf.length() < 80) textBuf += (char)c;
  }
}

// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  bus::begin();
  fleet::begin();
  ledger::begin();
  Serial.printf("\nCellmate %s\n", CELLMATE_VERSION_STR);
  Serial.printf("Data line idle: %s\n", bus::idleLevel() ? "HIGH (pull-up OK)" : "LOW - check the 4.7k pull-up from D1 to 3V3");
  startWifi();
  if (!apMode) MDNS.begin(HOSTNAME);
  setupOta();
  setupWeb();
  Serial.println("Type help for commands.");
}

void loop() {
  if (apMode) dns.processNextRequest();
  ArduinoOTA.handle();
  server.handleClient();
  pollSerial();
  ledger::service();   // v2.1: the newest reading to Packrat, after its reply has gone
}
