// SPDX-License-Identifier: GPL-3.0-only
// Added 2026-12-27: halo_mqtt keeps the topics and checks of the YAML lambdas it replaced.
// Modified 2026-12-28: auto/set and auto/state. 2026-12-31: mode/set and mode/state.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

#include "halo_mqtt_logic.h"

using namespace esphome::halo_mqtt;

int main() {
  // Same topics, fields and ranges as the four on_message lambdas.
  const SetTopic want[] = {{"front/set", 0, 0, 1}, {"back/set", 1, 0, 1}, {"brightness/set", 2, 0, 100},
                           {"temperature/set", 3, 2700, 6500}, {"auto/set", 4, 0, 1}, {"mode/set", 5, 0, 7}};
  static_assert(sizeof want / sizeof want[0] == SET_TOPIC_COUNT, "a command topic without its check");
  for (size_t i = 0; i < SET_TOPIC_COUNT; i++) {
    assert(strcmp(SET_TOPICS[i].suffix, want[i].suffix) == 0);
    assert(SET_TOPICS[i].field == want[i].field && SET_TOPICS[i].lo == want[i].lo && SET_TOPICS[i].hi == want[i].hi);
  }
  // Same states, in the same order, as the interval lambda.
  const char *states[] = {"front/state", "back/state", "brightness/state", "temperature/state", "radio", "radio/status",
                          "auto/state", "mode/state"};
  static_assert(sizeof states / sizeof states[0] == STATE_TOPIC_COUNT, "a state topic without its check");
  for (size_t i = 0; i < STATE_TOPIC_COUNT; i++)
    assert(strcmp(STATE_TOPICS[i], states[i]) == 0);

  // The lambdas' payload check.
  int v = -1;
  assert(parse_value("1", 0, 1, &v) && v == 1);
  assert(parse_value("0", 0, 1, &v) && v == 0);
  assert(parse_value("1.0", 0, 1, &v) && v == 1);
  assert(parse_value("4000", 2700, 6500, &v) && v == 4000);
  assert(parse_value("100", 0, 100, &v) && v == 100);
  assert(parse_value("0", 0, 100, &v) && v == 0);  // MQTT accepts brightness 0, the page asks 1..100
  for (const char *bad : {"", "2", "-1", "1.5", "1e0", " 1", "1 ", "abc", "01234567890", "0x1", "..", "1."}) {
    if (strcmp(bad, "1.") == 0) {  // strtod reads "1." whole, as the lambda did
      assert(parse_value(bad, 0, 1, &v) && v == 1);
      continue;
    }
    assert(!parse_value(bad, 0, 1, &v));
  }
  assert(!parse_value("2699", 2700, 6500, &v) && !parse_value("6501", 2700, 6500, &v));

  assert(topic_prefix("benq/halo") && topic_prefix("home/desk/halo") && topic_prefix("a") &&
         topic_prefix("salon_2/halo-1.v2"));
  for (const char *bad : {"", "/", "/a", "a/", "a//b", "a/+", "a/#", "a b", "\xc3\xa9", "$SYS"})
    assert(!topic_prefix(bad));
  assert(topic_prefix(std::string(64, 'a')) && !topic_prefix(std::string(65, 'a')));
  assert(host_name("192.0.2.5") && host_name("mqtt.home.arpa") && !host_name("") && !host_name(".x") &&
         !host_name("a b") && !host_name(std::string(64, 'a')));
  puts("OK mqtt");
}
