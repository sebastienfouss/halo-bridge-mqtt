/* SPDX-License-Identifier: GPL-3.0-only */
/* Added 2026-12-27: the MQTT rules that used to be lambdas in halo-mqtt.yaml,
 * without ESPHome, so tests/check.sh can run them. */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace esphome {
namespace halo_mqtt {

static constexpr size_t BROKER_MAX = 63;
static constexpr size_t TEXT_MAX = 64;  // MQTT user, MQTT password, topic prefix

/* The MQTT client's connection and the root of every topic. */
struct MqttValues {
  std::string broker;
  uint16_t port{1883};
  std::string username;
  std::string password;  // never sent to the page
  std::string prefix{"benq/halo"};
};

/* Commands under <prefix>/: front/set, back/set, brightness/set, temperature/set, auto/set (2026-12-28),
 * mode/set (2026-12-31). */
struct SetTopic {
  const char *suffix;
  int field;  // HaloBridge::command()
  int lo, hi;
};
static constexpr size_t SET_TOPIC_COUNT = 6;
extern const SetTopic SET_TOPICS[SET_TOPIC_COUNT];
/* Retained states under <prefix>/, in the order the YAML published them, then auto/state (2026-12-28)
 * and mode/state (2026-12-31). */
static constexpr size_t STATE_TOPIC_COUNT = 8;
extern const char *const STATE_TOPICS[STATE_TOPIC_COUNT];

/* The YAML's check on a command payload: digits and dots only, at most 10 characters,
 * a whole number in range. */
bool parse_value(const std::string &x, int lo, int hi, int *out);

bool printable_ascii(const std::string &s);
bool host_name(const std::string &s);
/* A topic root: letters, digits, - _ . and /, no empty level, no wildcard. */
bool topic_prefix(const std::string &s);

}  // namespace halo_mqtt
}  // namespace esphome
