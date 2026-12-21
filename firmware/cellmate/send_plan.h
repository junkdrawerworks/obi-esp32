// send_plan.h - v2.1: what Cellmate sends to Packrat for a reading, when it sends it, and what it does with the answer.
// No hardware in it: ledger.h does the sending, and the PC tests (firmware/tests/test_send_plan.cpp) check this.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "lxt_decode.h"

namespace sendplan {
// What a send came to: the ledger said ok; it turned the reading down for good (a wrong key, or an address that won't
// start: sent again, it would be turned down again); or no answer (no connection, a timeout, an HTTP error, or the
// ledger saying no for another reason, which may pass: tried again).
enum Outcome { SENT, REFUSED, NO_ANSWER };

// The code for an address HTTPClient won't start (no request made), in place of an HTTP status.
const int BAD_ADDRESS = -1000;

// The outcome of a send, from code (the HTTP status; HTTPClient's own are negative: no connection, a timeout; or
// BAD_ADDRESS) and body (the answer's text when the status is 200). say (n bytes) gets the words for the page and the
// serial monitor: saved to Packrat, wrong key, bad address, ledger HTTP <code>, or ledger said no: <the ledger's error>.
// Only a wrong key and a bad address are refusals. Any other no from the ledger is tried again: Code.gs waits 20 s for
// its lock and answers {"ok":false,"error":"Lock timeout..."} when Home Assistant's pull or a phone's batch holds it
// longer, and an Apps Script error page answers 200 too.
inline Outcome outcomeOf(int code, const char *body, char *say, size_t n) {
  if (code == BAD_ADDRESS) { snprintf(say, n, "bad address"); return REFUSED; }
  if (code != 200) { snprintf(say, n, "ledger HTTP %d", code); return NO_ANSWER; }
  if (strstr(body, "\"ok\":true")) { snprintf(say, n, "saved to Packrat"); return SENT; }
  if (strstr(body, "bad key")) { snprintf(say, n, "wrong key"); return REFUSED; }
  // the ledger's error, when it gave one, kept to plain characters (the page puts it inside JSON) and without its full stop
  char err[73] = "";
  const char *e = strstr(body, "\"error\":\"");
  for (size_t i = 0, j = e ? 9 : 0; e && e[j] && e[j] != '"' && i < sizeof err - 1; j++) {
    if (e[j] == '\\') { if (!e[++j]) break; continue; }
    if (e[j] >= 0x20 && e[j] < 0x7f) err[i++] = e[j];
  }
  for (size_t k = strlen(err); k && (err[k - 1] == '.' || err[k - 1] == ' '); k--) err[k - 1] = 0;
  if (err[0]) snprintf(say, n, "ledger said no: %s", err); else snprintf(say, n, "ledger said no");
  return NO_ANSWER;
}

// A JSON string: quotes and backslashes escaped, control characters left out. S is Arduino's String, or std::string in
// the PC tests.
template <class S> void jsonStr(S &o, const char *s) {
  o += '"';
  for (const char *p = s; *p; p++) { if (*p == '"' || *p == '\\') o += '\\'; if ((uint8_t)*p >= 0x20) o += *p; }
  o += '"';
}

// The reading as Packrat stores it: the request without its key, which goes in as it's sent (so a key fixed after the
// read still works). t is the clock in seconds (before 2023: not set yet). With a time it's a put under
// <rom hex>-<at> (30 characters, inside the ledger's id rule), so the same reading sent again after an answer lost on
// the way (the ledger wrote it, the redirect's answer timed out) rewrites its own row instead of adding a second. A
// reading with no time can't be named that way and goes as an add.
template <class S> S body(const lxt::Info &info, bool liveOk, const lxt::Live &live, lxt::Verdict verdict, const char *model,
                          const char *label, const char *from, time_t t) {
  char rom[17]; lxt::romHex(info.romId, rom);
  char n[40];
  S o;
  bool timed = t > 1700000000;
  char at[24] = "";
  if (timed) snprintf(at, sizeof at, "%lu000", (unsigned long)t);   // ms, as the apps keep times
  if (timed) { o += "\"op\":\"put\",\"app\":\"packrat\",\"coll\":\"reads\",\"id\":\""; o += rom; o += '-'; o += at; o += '"'; }
  else o += "\"op\":\"add\",\"app\":\"packrat\",\"coll\":\"reads\"";
  o += ",\"doc\":{\"rom\":"; jsonStr(o, rom);
  o += ",\"model\":"; jsonStr(o, model);
  o += ",\"label\":"; jsonStr(o, label);
  snprintf(n, sizeof n, ",\"cycles\":%u", (unsigned)info.chargeCount); o += n;
  o += ",\"locked\":"; o += info.locked ? "true" : "false";
  snprintf(n, sizeof n, ",\"capAh\":%u.%u", (unsigned)info.capacityTenths / 10, (unsigned)info.capacityTenths % 10); o += n;
  snprintf(n, sizeof n, "20%02u-%02u-%02u", (unsigned)info.mfgYear, (unsigned)info.mfgMonth, (unsigned)info.mfgDay);
  o += ",\"mfg\":"; jsonStr(o, n);
  if (liveOk) {
    o += ",\"cells\":[";
    for (int i = 0; i < 5; i++) { if (i) o += ','; snprintf(n, sizeof n, "%u", (unsigned)live.cellmV[i]); o += n; }
    snprintf(n, sizeof n, "],\"spreadmV\":%u,\"packmV\":%u", (unsigned)live.diffmV, (unsigned)live.packmV); o += n;
    int c = live.tempCellCx100, tenths = c >= 0 ? (c + 5) / 10 : -((5 - c) / 10);   // to 0.1 degree, halves away from 0
    snprintf(n, sizeof n, ",\"tempC\":%s%d.%d", tenths < 0 ? "-" : "", (tenths < 0 ? -tenths : tenths) / 10, (tenths < 0 ? -tenths : tenths) % 10); o += n;
    o += ",\"verdict\":"; jsonStr(o, lxt::verdictName(verdict));
  }
  if (timed) { o += ",\"at\":"; o += at; }
  o += ",\"from\":"; jsonStr(o, from);
  o += "}}";                                  // the doc, and the request it goes in (sent as {"key":…,<this>)
  return o;
}

struct Plan {
  int tries = 0;
  uint32_t nextTry = 0;
  bool wasOnline = false;
  // A new reading to send, or a new address or key: try at once.
  void fresh() { tries = 0; nextTry = 0; }
  // Each pass of loop(): whether to send the waiting reading now. A reading that got no answer is tried again a minute
  // later, three tries in all, then not until Cellmate joins its home Wi-Fi again (or restarts: it's kept in flash).
  bool due(bool waiting, bool online, uint32_t now) {
    if (online && !wasOnline) fresh();
    wasOnline = online;
    return waiting && online && tries < 3 && (int32_t)(now - nextTry) >= 0;
  }
  // After a send: true when the reading is done with (sent, or turned down), false when it waits to be tried again.
  bool done(Outcome o, uint32_t now) {
    if (o != NO_ANSWER) return true;
    tries++; nextTry = now + 60000;
    return false;
  }
};
}  // namespace sendplan
