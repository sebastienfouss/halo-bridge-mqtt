/* SPDX-License-Identifier: GPL-3.0-only */
#include "halo_mqtt_logic.h"

#include <cmath>
#include <cstdlib>

namespace esphome {
namespace halo_mqtt {

const SetTopic SET_TOPICS[SET_TOPIC_COUNT] = {
    {"front/set", 0, 0, 1},
    {"back/set", 1, 0, 1},
    {"brightness/set", 2, 0, 100},
    {"temperature/set", 3, 2700, 6500},
    {"auto/set", 4, 0, 1},  // Added 2026-12-28
    {"mode/set", 5, 0, 7},  // Added 2026-12-31: halo_bridge/halo_mode.h
};

const char *const STATE_TOPICS[STATE_TOPIC_COUNT] = {
    "front/state", "back/state", "brightness/state", "temperature/state", "radio", "radio/status",
    "auto/state",  // Added 2026-12-28
    "mode/state",  // Added 2026-12-31
};

bool parse_value(const std::string &x, int lo, int hi, int *out) {
  if (x.empty() || x.size() > 10 || x.find_first_not_of("0123456789.") != std::string::npos)
    return false;
  char *end = nullptr;
  double v = strtod(x.c_str(), &end);
  if (end != x.c_str() + x.size() || v < lo || v > hi || v != floor(v))
    return false;
  *out = static_cast<int>(v);
  return true;
}

// Typed on a keyboard, sent the same by every browser: no accents, no control characters.
bool printable_ascii(const std::string &s) {
  for (unsigned char c : s)
    if (c < 0x20 || c > 0x7e)
      return false;
  return true;
}

static bool name_char(unsigned char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-';
}

bool host_name(const std::string &s) {
  if (s.empty() || s.size() > BROKER_MAX || s.front() == '.' || s.front() == '-')
    return false;
  for (unsigned char c : s)
    if (!name_char(c))
      return false;
  return true;
}

bool topic_prefix(const std::string &s) {
  if (s.empty() || s.size() > TEXT_MAX || s.front() == '/' || s.back() == '/' || s.find("//") != std::string::npos)
    return false;
  for (unsigned char c : s)
    if (!name_char(c) && c != '_' && c != '/')
      return false;
  return true;
}

}  // namespace halo_mqtt
}  // namespace esphome
