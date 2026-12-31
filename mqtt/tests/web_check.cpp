// SPDX-License-Identifier: GPL-3.0-only
// Added 2026-12-27: the web API's parsing and JSON, without ESPHome. 2026-12-28: Auto. 2026-12-29: Wi-Fi.
// 2026-12-31: mode.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

#include "halo_web_logic.h"

using namespace esphome::halo_web;

static const char *parse(const char *front, const char *back, const char *bri, const char *temp, Command *cmd,
                         const char *aut = nullptr, const char *mode = nullptr) {
  std::string v[FIELD_COUNT];
  const std::string *raw[FIELD_COUNT] = {};
  const char *in[FIELD_COUNT] = {front, back, bri, temp, aut, mode};
  for (int f = 0; f < FIELD_COUNT; f++)
    if (in[f]) {
      v[f] = in[f];
      raw[f] = &v[f];
    }
  return parse_command(raw, cmd);
}

int main() {
  int x = -7;
  // Same rules as the MQTT lambdas.
  assert(parse_value("1", 0, 1, &x) && x == 1);
  assert(parse_value("1.0", 0, 1, &x) && x == 1);
  assert(parse_value("6500", 2700, 6500, &x) && x == 6500);
  for (const char *bad : {"", "1.5", "-1", "2", "abc", "1e2", "0x1", ".", "1 ", " 1", "12345678901"})
    assert(!parse_value(bad, 0, 1, &x));
  assert(!parse_value("2699", 2700, 6500, &x) && !parse_value("6501", 2700, 6500, &x));

  Command c;
  assert(parse(nullptr, nullptr, nullptr, nullptr, &c) != nullptr);
  // The page's "Tout éteindre": both fields, one command.
  assert(parse("0", "0", nullptr, nullptr, &c) == nullptr);
  assert(c.has[FIELD_FRONT] && c.has[FIELD_BACK] && !c.has[FIELD_BRIGHTNESS] && !c.has[FIELD_TEMPERATURE]);
  assert(c.value[FIELD_FRONT] == 0 && c.value[FIELD_BACK] == 0);
  // Brightness 0 is MQTT's "all off"; the web contract starts at 1.
  assert(parse(nullptr, nullptr, "0", nullptr, &c) != nullptr);
  assert(parse(nullptr, nullptr, "100", nullptr, &c) == nullptr && c.value[FIELD_BRIGHTNESS] == 100);
  assert(parse(nullptr, nullptr, "101", nullptr, &c) != nullptr);
  assert(parse(nullptr, nullptr, nullptr, "4000", &c) == nullptr && c.value[FIELD_TEMPERATURE] == 4000);
  // One bad field refuses the whole request: nothing half-applied.
  assert(parse("1", nullptr, nullptr, "9000", &c) != nullptr && !c.has[FIELD_FRONT]);
  assert(strstr(parse(nullptr, "x", nullptr, nullptr, &c), "back") != nullptr);
  // Auto (2026-12-28): 0 or 1, alone or with the zones, never with a level.
  assert(parse(nullptr, nullptr, nullptr, nullptr, &c, "1") == nullptr && c.has[FIELD_AUTO] && c.value[FIELD_AUTO] == 1);
  assert(parse(nullptr, nullptr, nullptr, nullptr, &c, "0") == nullptr && c.value[FIELD_AUTO] == 0);
  assert(parse("1", nullptr, nullptr, nullptr, &c, "1") == nullptr && c.has[FIELD_FRONT] && c.has[FIELD_AUTO]);
  assert(strstr(parse(nullptr, nullptr, nullptr, nullptr, &c, "2"), "auto") != nullptr && !c.has[FIELD_AUTO]);
  assert(parse(nullptr, nullptr, "50", nullptr, &c, "1") != nullptr && !c.has[FIELD_BRIGHTNESS] && !c.has[FIELD_AUTO]);
  assert(parse(nullptr, nullptr, nullptr, "4000", &c, "0") != nullptr && !c.has[FIELD_TEMPERATURE]);
  assert(strcmp(FIELD_NAMES[FIELD_AUTO], "auto") == 0);
  // Mode (2026-12-31): 0 to 7, alone.
  for (int m = 0; m <= 7; m++) {
    const std::string text = std::to_string(m);
    assert(parse(nullptr, nullptr, nullptr, nullptr, &c, nullptr, text.c_str()) == nullptr);
    assert(c.has[FIELD_MODE] && c.value[FIELD_MODE] == m && !c.has[FIELD_FRONT] && !c.has[FIELD_AUTO]);
  }
  assert(parse(nullptr, nullptr, nullptr, nullptr, &c, nullptr, "7.0") == nullptr && c.value[FIELD_MODE] == 7);
  for (const char *bad : {"8", "-1", "1.5", ""})
    assert(strstr(parse(nullptr, nullptr, nullptr, nullptr, &c, nullptr, bad), "mode") != nullptr && !c.has[FIELD_MODE]);
  assert(parse("1", nullptr, nullptr, nullptr, &c, nullptr, "3") != nullptr && !c.has[FIELD_MODE] && !c.has[FIELD_FRONT]);
  assert(parse(nullptr, nullptr, "50", nullptr, &c, nullptr, "3") != nullptr && !c.has[FIELD_MODE]);
  assert(parse(nullptr, nullptr, nullptr, nullptr, &c, "1", "7") != nullptr && !c.has[FIELD_MODE]);
  assert(strcmp(FIELD_NAMES[FIELD_MODE], "mode") == 0);

  State s;
  s.status = "waiting for the radio";
  s.user = "admin";
  s.default_password = true;
  assert(state_json(s) ==
         "{\"front\":-1,\"back\":-1,\"brightness\":-1,\"temperature\":-1,\"auto\":false,\"mode\":-1,\"radio\":false,"
         "\"status\":\"waiting for the radio\",\"mqtt\":false,\"rssi\":null,\"address\":\"\","
         "\"pairing\":false,\"uptime\":0,\"user\":\"admin\",\"default_password\":true,\"journal\":0}");
  s = {1, 0, 72, 4025, 5, true, true, "lamp didn't \"answer\"\n", true, true, -71, 0x1A2B3C4Du, true, 4210, "admin", false};
  assert(state_json(s) ==
         "{\"front\":1,\"back\":0,\"brightness\":72,\"temperature\":4025,\"auto\":true,\"mode\":5,\"radio\":true,"
         "\"status\":\"lamp didn't \\\"answer\\\"\\u000a\",\"mqtt\":true,\"rssi\":-71,\"address\":\"1A2B3C4D\","
         "\"pairing\":true,\"uptime\":4210,\"user\":\"admin\",\"default_password\":false,\"journal\":0}");
  s.address = 0xAu;
  assert(state_json(s).find("\"address\":\"0000000A\"") != std::string::npos);

  // The page's own password.
  assert(check_new_password("admin", "admin") != nullptr);           // too short, and the default
  assert(check_new_password("admin123", "admin") == nullptr);
  assert(check_new_password("adminadmin", "adminadmin") != nullptr); // the default, long or not
  assert(check_new_password("1234567", "admin") != nullptr);
  assert(check_new_password(std::string(64, 'x'), "admin") == nullptr);
  assert(check_new_password(std::string(65, 'x'), "admin") != nullptr);
  assert(check_new_password("motdepassé", "admin") != nullptr);      // UTF-8: not plain ASCII
  assert(check_new_password("tab\there!", "admin") != nullptr);
  assert(check_new_password("with space:and+", "admin") == nullptr);

  // MQTT settings.
  MqttValues cur{"broker.lan", 1883, "halo", "secret", "benq/halo"}, out;
  std::string b = "192.0.2.5", port = "1884", u = "", pw = "new";
  assert(parse_mqtt(&b, &port, nullptr, nullptr, nullptr, cur, &out) == nullptr);
  assert(out.broker == "192.0.2.5" && out.port == 1884 && out.username == "halo" && out.password == "secret" &&
         out.prefix == "benq/halo");
  assert(parse_mqtt(&b, &port, nullptr, &pw, nullptr, cur, &out) == nullptr && out.password == "new");
  assert(parse_mqtt(&b, &port, &u, &pw, nullptr, cur, &out) == nullptr && out.username.empty() && out.password.empty());
  std::string bad_host = "mqtt broker", dash = "-x", long_host(64, 'a'), port0 = "0", port_big = "65536";
  assert(parse_mqtt(nullptr, &port, nullptr, nullptr, nullptr, cur, &out) != nullptr);
  assert(parse_mqtt(&bad_host, &port, nullptr, nullptr, nullptr, cur, &out) != nullptr);
  assert(parse_mqtt(&dash, &port, nullptr, nullptr, nullptr, cur, &out) != nullptr);
  assert(parse_mqtt(&long_host, &port, nullptr, nullptr, nullptr, cur, &out) != nullptr);
  assert(parse_mqtt(&b, nullptr, nullptr, nullptr, nullptr, cur, &out) != nullptr);
  assert(parse_mqtt(&b, &port0, nullptr, nullptr, nullptr, cur, &out) != nullptr);
  assert(parse_mqtt(&b, &port_big, nullptr, nullptr, nullptr, cur, &out) != nullptr);
  std::string port_max = "65535", host = "mqtt-1.home.arpa";
  assert(parse_mqtt(&host, &port_max, nullptr, nullptr, nullptr, cur, &out) == nullptr && out.port == 65535);
  // The prefix: kept when absent, checked when given, and nothing changes on an error.
  std::string pre = "home/desk/halo";
  assert(parse_mqtt(&b, &port, nullptr, nullptr, &pre, cur, &out) == nullptr && out.prefix == "home/desk/halo");
  for (const char *bad : {"", "/benq", "benq/", "benq//halo", "benq/+", "benq/#", "benq halo", "bénq/halo"}) {
    std::string x = bad;
    out = cur;
    assert(parse_mqtt(&b, &port, nullptr, nullptr, &x, cur, &out) != nullptr);
    assert(out.broker == cur.broker && out.prefix == cur.prefix);
  }
  // The password never reaches the page.
  std::string j = mqtt_json(cur, true, false);
  assert(j == "{\"broker\":\"broker.lan\",\"port\":1883,\"username\":\"halo\",\"password_set\":true,"
              "\"prefix\":\"benq/halo\",\"custom\":true,\"firmware\":false}");
  assert(j.find("secret") == std::string::npos);
  assert(mqtt_json(MqttValues{"b", 1, "", "", "p"}, false, true).find("\"password_set\":false") != std::string::npos);
  assert(mqtt_json(MqttValues{"b", 1, "", "", "p"}, false, true).find("\"firmware\":true") != std::string::npos);

  // Wi-Fi: the network, then the password, as WPA2 takes them.
  {
    std::string ssid = "Maison", open_net = "", short_pw = "1234567", pw8 = "12345678";
    std::string pw63(63, 'a'), pw64hex(64, 'F'), pw64(64, 'a'), pw65(65, 'a');
    pw64[10] = 'g';  // 64 characters, not all hex
    assert(check_wifi(&ssid, &open_net) == nullptr);  // an open network
    assert(check_wifi(&ssid, &pw8) == nullptr);
    assert(check_wifi(&ssid, &pw63) == nullptr);
    assert(check_wifi(&ssid, &pw64hex) == nullptr);
    assert(check_wifi(&ssid, &short_pw) != nullptr);
    assert(check_wifi(&ssid, &pw64) != nullptr);
    assert(check_wifi(&ssid, &pw65) != nullptr);
    assert(check_wifi(&ssid, nullptr) != nullptr);
    assert(check_wifi(nullptr, &pw8) != nullptr);
    std::string accent = "motdepasse\xc3\xa9";  // é
    assert(check_wifi(&ssid, &accent) != nullptr);
    std::string empty = "", s32(32, 'x'), s33(33, 'x'), tab = "Mai\tson", utf8 = "Maison de S\xc3\xa9" "bastien";
    assert(check_wifi(&empty, &pw8) != nullptr);
    assert(check_wifi(&s32, &pw8) == nullptr);
    assert(check_wifi(&s33, &pw8) != nullptr);
    assert(check_wifi(&tab, &pw8) != nullptr);
    assert(check_wifi(&utf8, &pw8) == nullptr);  // SSIDs may have accents: 32 bytes, not characters
    std::string s31e = std::string(31, 'x') + "\xc3\xa9";  // 32 characters, 33 bytes
    assert(check_wifi(&s31e, &pw8) != nullptr);
    // The password never reaches the page; the network's name is escaped.
    WifiInfo w;
    w.name = "halo-bridge-a1b2c3";
    w.connected = true;
    w.ssid = "Le \"wifi\"";
    w.ip = "192.0.2.51";
    assert(wifi_json(w) == "{\"name\":\"halo-bridge-a1b2c3\",\"connected\":true,\"ssid\":\"Le \\\"wifi\\\"\","
                           "\"ip\":\"192.0.2.51\"}");
    assert(wifi_json(WifiInfo{"h", false, "", ""}) == "{\"name\":\"h\",\"connected\":false,\"ssid\":\"\",\"ip\":\"\"}");
  }

  // Added 2026-12-29: the log.
  {
    Journal j;
    assert(j.version() == 0);
    assert(j.body() == "\"version\":0,\"entries\":[]");
    j.add(0, entry_start("power"));
    j.add(2, entry_status("ready"));
    assert(j.version() == 2);
    assert(journal_json(5, j.body()) ==
           "{\"now\":5,\"version\":2,\"entries\":[{\"t\":0,\"k\":\"start\",\"reason\":\"power\"},"
           "{\"t\":2,\"k\":\"status\",\"status\":\"ready\"}]}");
    // One dial turn: the notches within MERGE_S of the last one replace it.
    j.add(10, entry_level(FIELD_BRIGHTNESS, 50), "remote:brightness");
    j.add(12, entry_level(FIELD_BRIGHTNESS, 44), "remote:brightness");
    j.add(15, entry_level(FIELD_BRIGHTNESS, 38), "remote:brightness");
    assert(j.version() == 5);
    std::string b = j.body();
    assert(b.find("\"brightness\":50") == std::string::npos && b.find("\"brightness\":44") == std::string::npos);
    assert(b.find("{\"t\":15,\"k\":\"level\",\"brightness\":38}") != std::string::npos);
    j.add(19, entry_level(FIELD_BRIGHTNESS, 30), "remote:brightness");  // 4 s later: a new entry
    j.add(20, entry_level(FIELD_TEMPERATURE, 3700), "remote:temperature");  // another key: a new entry
    j.add(21, entry_auto(true), "");
    j.add(22, entry_auto(true));
    b = j.body();
    size_t n = 0;
    for (size_t i = b.find("{\"t\""); i != std::string::npos; i = b.find("{\"t\"", i + 1))
      n++;
    assert(n == 7);  // start, status, one dial turn, 30 %, 3700 K, Auto twice (no key: no merge)
    // Full: the oldest go, the newest stay, oldest first.
    Journal full;
    for (uint32_t t = 0; t < Journal::SIZE + 3; t++)
      full.add(t, entry_password());
    b = full.body();
    assert(b.find("{\"t\":2,") == std::string::npos);
    assert(b.find("\"entries\":[{\"t\":3,") != std::string::npos);
    assert(b.find("{\"t\":52,\"k\":\"password\"}]") != std::string::npos);

    Command c;
    c.has[FIELD_FRONT] = true;
    c.value[FIELD_FRONT] = 1;
    c.has[FIELD_BRIGHTNESS] = true;
    c.value[FIELD_BRIGHTNESS] = 40;
    assert(entry_command("web", c, nullptr) ==
           "\"k\":\"cmd\",\"src\":\"web\",\"front\":1,\"brightness\":40,\"ok\":true");
    Command a;
    a.has[FIELD_AUTO] = true;
    a.value[FIELD_AUTO] = 0;
    assert(entry_command("mqtt", a, "Commande refusée par le pont") ==
           "\"k\":\"cmd\",\"src\":\"mqtt\",\"auto\":0,\"ok\":false,\"error\":\"Commande refusée par le pont\"");
    Command m;
    m.has[FIELD_MODE] = true;
    m.value[FIELD_MODE] = 7;
    assert(entry_command("web", m, nullptr) == "\"k\":\"cmd\",\"src\":\"web\",\"mode\":7,\"ok\":true");
    assert(entry_command("web", m, nullptr, "wait") ==
           "\"k\":\"cmd\",\"src\":\"web\",\"mode\":7,\"ok\":true,\"note\":\"wait\"");
    assert(entry_command("web", m, "Radio hors ligne : commande ignorée", "same").find("note") == std::string::npos);
    assert(entry_held(7, false) == "\"k\":\"held\",\"mode\":7,\"applied\":false");
    assert(entry_held(3, true) == "\"k\":\"held\",\"mode\":3,\"applied\":true");
    assert(entry_pair("mqtt", nullptr) == "\"k\":\"pair\",\"src\":\"mqtt\",\"ok\":true");
    assert(entry_zones(true, false, true) == "\"k\":\"zones\",\"front\":1,\"back\":0,\"remote\":true");
    assert(entry_level(FIELD_TEMPERATURE, 2700) == "\"k\":\"level\",\"temperature\":2700");
    assert(entry_auto(false) == "\"k\":\"auto\",\"on\":false");
    assert(entry_link("wifi", true) == "\"k\":\"wifi\",\"up\":true");
    assert(entry_link("mqtt", false) == "\"k\":\"mqtt\",\"up\":false");
    // A status the page can't foresee is escaped.
    assert(entry_status("paired: \"x\"") == "\"k\":\"status\",\"status\":\"paired: \\\"x\\\"\"");
  }

  assert(result_json(nullptr) == "{\"ok\":true}");
  assert(result_json("Radio hors ligne") == "{\"ok\":false,\"error\":\"Radio hors ligne\"}");
  puts("OK web");
}
