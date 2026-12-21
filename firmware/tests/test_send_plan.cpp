// PC tests for firmware/cellmate/send_plan.h: what a reading sends to Packrat, when it's sent and tried again, and
// what an answer comes to. Build and run: firmware/tests/run_tests.sh
#include "../cellmate/send_plan.h"
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
using namespace sendplan;
static int passed = 0, failed = 0;
#define CHECK(cond, msg) do { if (cond) passed++; else { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, msg); } } while (0)

int main() {
  { Plan p; p.fresh();
    CHECK(p.due(true, true, 1000), "a reading just read, on home Wi-Fi: sent at once (after the reply has gone)");
    CHECK(p.done(SENT, 1000), "the ledger said ok: done with");
    CHECK(!p.due(false, true, 1100), "nothing waiting: nothing sent"); }
  { Plan p; p.fresh(); p.due(true, true, 0);
    CHECK(p.done(REFUSED, 0), "turned down (a wrong key): done with, not tried again and again"); }
  { Plan p; p.fresh(); int sends = 0;
    for (uint32_t t = 0; t < 10 * 60000; t += 500) if (p.due(true, true, t)) { sends++; p.done(NO_ANSWER, t); }
    CHECK(sends == 3, "no answer: tried three times, a minute apart, in ten minutes on Wi-Fi");
    CHECK(!p.due(true, true, 11 * 60000), "... and not again while it stays on");
    p.due(true, false, 11 * 60000 + 1);
    CHECK(p.due(true, true, 11 * 60000 + 2), "... until it joins home Wi-Fi again: tried at once"); }
  { Plan p; p.fresh(); p.due(true, true, 0); p.done(NO_ANSWER, 0);
    CHECK(!p.due(true, true, 59999) && p.due(true, true, 60000), "the second try a minute after the first"); }
  { Plan p; p.fresh();
    CHECK(!p.due(true, false, 0), "away from home Wi-Fi (its hotspot): kept, not sent");
    CHECK(p.due(true, true, 5000), "home Wi-Fi: sent"); }
  { Plan p; p.fresh(); for (int i = 0; i < 3; i++) { p.due(true, true, i * 60000); p.done(NO_ANSWER, i * 60000); }
    p.fresh(); CHECK(p.due(true, true, 200000), "a new reading, or the key fixed on the Packrat card: tried at once"); }
  { Plan p; p.fresh(); p.due(true, true, 0xFFFFFF00u); p.done(NO_ANSWER, 0xFFFFFF00u);
    CHECK(!p.due(true, true, 0xFFFFFFF0u) && p.due(true, true, 60000), "millis() wrapping past 49 days"); }
  // ---- what an answer comes to: only a wrong key and an address that won't start are refusals
  { char say[96];
    CHECK(outcomeOf(200, "{\"ok\":true,\"id\":\"x\",\"updated\":1}", say, sizeof say) == SENT && !strcmp(say, "saved to Packrat"), "ok: sent");
    CHECK(outcomeOf(200, "{\"ok\":false,\"error\":\"bad key\"}", say, sizeof say) == REFUSED && !strcmp(say, "wrong key"), "a wrong key: turned down, not tried again");
    CHECK(outcomeOf(BAD_ADDRESS, "", say, sizeof say) == REFUSED && !strcmp(say, "bad address"), "an address that won't start: turned down");
    CHECK(outcomeOf(200, "{\"ok\":false,\"error\":\"Lock timeout: another process was holding the lock for too long.\"}", say, sizeof say) == NO_ANSWER,
          "the ledger's lock timed out (Home Assistant's pull held the sheet): tried again, not dropped");
    CHECK(!strcmp(say, "ledger said no: Lock timeout: another process was holding the lock for too long"), "... and the page is told why, without a doubled full stop");
    CHECK(outcomeOf(200, "<!DOCTYPE html><title>Error</title>", say, sizeof say) == NO_ANSWER && !strcmp(say, "ledger said no"), "an Apps Script error page: tried again");
    CHECK(outcomeOf(200, "{\"ok\":false,\"error\":\"the sheet has no packrat.reads tab: rename it back\"}", say, sizeof say) == NO_ANSWER, "a tab renamed by hand: tried again once it's back");
    CHECK(outcomeOf(200, "{\"ok\":false,\"error\":\"a \\\"quoted\\\" word\\nand a line\"}", say, sizeof say) == NO_ANSWER && !strchr(say, '"') && !strchr(say, '\\') && !strchr(say, '\n'),
          "the ledger's words go on the page without quotes, backslashes or line breaks (the page puts them in JSON)");
    CHECK(outcomeOf(-11, "", say, sizeof say) == NO_ANSWER && !strcmp(say, "ledger HTTP -11"), "a timeout: tried again");
    CHECK(outcomeOf(500, "", say, sizeof say) == NO_ANSWER && !strcmp(say, "ledger HTTP 500"), "an HTTP error: tried again");
    std::string longErr = "{\"ok\":false,\"error\":\"" + std::string(300, 'x') + "\"}";
    CHECK(outcomeOf(200, longErr.c_str(), say, sizeof say) == NO_ANSWER && strlen(say) < sizeof say, "a long error fits"); }
  // ---- what a reading sends
  { lxt::Info info{}; lxt::Live live{};
    const uint8_t rom[8] = {0x04, 0x5E, 0xA1, 0x9C, 0x7E, 0x11, 0x90, 0xAB};
    memcpy(info.romId, rom, 8); info.chargeCount = 37; info.locked = false; info.capacityTenths = 50; info.mfgYear = 21; info.mfgMonth = 3; info.mfgDay = 9;
    const uint16_t cells[5] = {3920, 3925, 3918, 3921, 3922};
    for (int i = 0; i < 5; i++) live.cellmV[i] = cells[i];
    live.diffmV = 7; live.packmV = 19606; live.tempCellCx100 = 2345;
    // a reading with the clock set: a put under rom-at, so sent again it rewrites the same row
    std::string a = body<std::string>(info, true, live, lxt::V_OK, "BL1850B", "pack 01", "cellmate 2.1.0", (time_t)1764300000);
    std::string want = "\"op\":\"put\",\"app\":\"packrat\",\"coll\":\"reads\",\"id\":\"045EA19C7E1190AB-1764300000000\",\"doc\":{\"rom\":\"045EA19C7E1190AB\","
      "\"model\":\"BL1850B\",\"label\":\"pack 01\",\"cycles\":37,\"locked\":false,\"capAh\":5.0,\"mfg\":\"2021-03-09\",\"cells\":[3920,3925,3918,3921,3922],"
      "\"spreadmV\":7,\"packmV\":19606,\"tempC\":23.5,\"verdict\":\"ok\",\"at\":1764300000000,\"from\":\"cellmate 2.1.0\"}}";
    CHECK(a == want, "a timed reading goes as a put under <rom>-<at>");
    if (a != want) printf("  got  %s\n  want %s\n", a.c_str(), want.c_str());
    CHECK(body<std::string>(info, true, live, lxt::V_OK, "BL1850B", "pack 01", "cellmate 2.1.0", (time_t)1764300000) == a, "the same reading, built again for a retry, is the same request");
    std::string id = a.substr(a.find("\"id\":\"") + 6); id = id.substr(0, id.find('"'));
    bool idOk = id.size() <= 60 && !id.empty();
    for (char c : id) idOk = idOk && (isalnum((unsigned char)c) || c == '_' || c == '.' || c == ':' || c == '-');
    CHECK(idOk && id.size() == 30, "the id is inside Code.gs's id rule ([A-Za-z0-9_.:-]{1,60}), 30 characters");
    // the clock not set yet: an add, no id and no time
    std::string b = body<std::string>(info, false, live, lxt::V_OK, "BL1850B", "a \"quoted\" label", "cellmate 2.1.0", (time_t)5);
    CHECK(b == "\"op\":\"add\",\"app\":\"packrat\",\"coll\":\"reads\",\"doc\":{\"rom\":\"045EA19C7E1190AB\",\"model\":\"BL1850B\",\"label\":\"a \\\"quoted\\\" label\","
          "\"cycles\":37,\"locked\":false,\"capAh\":5.0,\"mfg\":\"2021-03-09\",\"from\":\"cellmate 2.1.0\"}}", "no time: an add, with no id and no at");
    if (b.find("\"op\":\"add\"") != 0) printf("  got  %s\n", b.c_str());
    // temperatures to 0.1 degree, below zero too
    live.tempCellCx100 = -150;
    CHECK(body<std::string>(info, true, live, lxt::V_OK, "m", "l", "f", 0).find("\"tempC\":-1.5,") != std::string::npos, "below zero");
    live.tempCellCx100 = -4;
    CHECK(body<std::string>(info, true, live, lxt::V_OK, "m", "l", "f", 0).find("\"tempC\":0.0,") != std::string::npos, "just below zero reads 0.0");
    live.tempCellCx100 = 2304;
    CHECK(body<std::string>(info, true, live, lxt::V_WATCH, "m", "l", "f", 0).find("\"tempC\":23.0,\"verdict\":\"watch\"") != std::string::npos, "23.04 reads 23.0"); }
  printf("%d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
