// ledger.h - v2.1: send each reading to the Switchboard ledger, where Packrat keeps every pack's history.
// Only when Cellmate is on your home Wi-Fi and the ledger address and key are saved (Packrat card on the page).
#pragma once
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <time.h>
#include "battery.h"
#include "send_plan.h"

namespace ledger {
static Preferences prefs;
// last: what happened to the newest reading, for the page and the serial monitor ("sending" while one waits to go).
static String url, key, last = "not set up";
// One reading waiting to go: the newest. Kept in flash, so it goes after a restart too. A read replies at once and
// loop() sends it (service()), so the page never waits on Google; when to try, and again, is send_plan.h's.
static String pending;
static sendplan::Plan plan;

inline bool online() { return WiFi.getMode() == WIFI_STA && WiFi.status() == WL_CONNECTED; }
inline void begin() {
  prefs.begin("ledger", false);
  url = prefs.getString("url", ""); key = prefs.getString("key", ""); pending = prefs.getString("pending", "");
  if (url.length() && key.length()) last = pending.length() ? "sending" : "ready";
}
inline bool configured() { return url.startsWith("https://script.google.com/") && key.length() >= 20; }
inline bool hasKey() { return key.length() > 0; }
inline void save(const String &u, const String &k) {
  if (u.length()) url = u;
  if (k.length()) key = k;
  prefs.putString("url", url); prefs.putString("key", key);
  last = !configured() ? "not set up" : pending.length() ? "sending" : "ready";
  plan.fresh();                              // a corrected address or key: try a waiting reading again now
}

// The reading as Packrat stores it, with its time if the clock is set: send_plan.h's body() (a put under
// <rom hex>-<at>, so a reading sent again rewrites its own row).
inline String body(const Reading &r, const char *label) {
  return sendplan::body<String>(r.info, r.liveOk, r.live, r.verdict, r.model, label, "cellmate " CELLMATE_VERSION_STR, time(nullptr));
}

// After a good read: it waits to go (replacing one that hasn't gone), and the reply goes straight back to the page.
inline void keep(const Reading &r, const char *label) {
  if (!configured()) { last = "not set up"; return; }
  if (pending.length()) Serial.println("Packrat: the reading before this one hadn't gone; this one takes its place");
  pending = body(r, label); prefs.putString("pending", pending);
  plan.fresh();
  last = online() ? "sending" : "not on home Wi-Fi";
}

// Sends the waiting reading. Returns what came of it (send_plan.h's outcomeOf); `last` says it, for the page.
inline sendplan::Outcome post() {
  WiFiClientSecure client; client.setInsecure();
  client.setHandshakeTimeout(15);            // seconds; its default is 120
  HTTPClient http;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);   // Google answers with a redirect, followed as a GET
  http.setReuse(false);                      // a new connection after Google's redirect to script.googleusercontent.com
  http.setConnectTimeout(8000);
  http.setTimeout(15000);
  int code = sendplan::BAD_ADDRESS;
  String res;
  if (http.begin(client, url)) {
    http.addHeader("Content-Type", "text/plain");
    String req = "{\"key\":"; sendplan::jsonStr(req, key.c_str()); req += "," + pending;
    code = http.POST(req);
    if (code == 200) res = http.getString();
    http.end();
  }
  char say[96];
  sendplan::Outcome o = sendplan::outcomeOf(code, res.c_str(), say, sizeof say);
  last = say;
  Serial.printf("Packrat: %s\n", last.c_str());
  return o;
}

// From loop(): the waiting reading goes when Cellmate is on its home Wi-Fi with the ledger set.
inline void service() {
  bool on = online(), waiting = pending.length() && configured();
  if (waiting && !on && last == "sending") last = "not on home Wi-Fi";
  if (!plan.due(waiting, on, millis())) return;
  last = "sending";
  if (plan.done(post(), millis())) { pending = ""; prefs.remove("pending"); }
}
}  // namespace ledger
