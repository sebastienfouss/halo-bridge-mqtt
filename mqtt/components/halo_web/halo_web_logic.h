/* SPDX-License-Identifier: GPL-3.0-only */
/* Added 2026-12-27: the web page's API, without ESPHome, so tests/check.sh can run it. 2026-12-28: auto.
 * 2026-12-29: the Wi-Fi network, and the journal. 2026-12-31: mode. */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "../halo_mqtt/halo_mqtt_logic.h"

namespace esphome {
namespace halo_web {

using halo_mqtt::MqttValues;
using halo_mqtt::parse_value;

/* Fields of POST /api/set, in the order they are applied. Matches HaloBridge::command().
 * Auto comes last, so front=1&auto=1 lights the front, then starts Auto with it.
 * Added 2026-12-31: mode, always alone (halo_bridge/halo_mode.h). */
enum Field : uint8_t {
  FIELD_FRONT = 0,
  FIELD_BACK = 1,
  FIELD_BRIGHTNESS = 2,
  FIELD_TEMPERATURE = 3,
  FIELD_AUTO = 4,
  FIELD_MODE = 5
};
static constexpr uint8_t FIELD_COUNT = 6;
extern const char *const FIELD_NAMES[FIELD_COUNT];

struct Command {
  bool has[FIELD_COUNT]{};
  int value[FIELD_COUNT]{};
};

/* raw[i] is the field's value, or nullptr when the request doesn't have it.
 * Returns nullptr when cmd holds at least one valid field, otherwise a French error
 * and an empty cmd. auto with brightness or temperature is refused: in Auto the lamp
 * sets both levels itself, and a level ends Auto. mode with any other field is refused. */
const char *parse_command(const std::string *const raw[FIELD_COUNT], Command *cmd);

/* The page's own password, which replaces the default one. */
static constexpr size_t PASSWORD_MIN = 8;
static constexpr size_t TEXT_MAX = 64;
const char *check_new_password(const std::string &password, const std::string &default_password);

/* POST /api/mqtt. Absent fields (nullptr) keep their current value; broker and port are
 * required. No user means no password. Returns nullptr and fills out, or a French error. */
const char *parse_mqtt(const std::string *broker, const std::string *port, const std::string *username,
                       const std::string *password, const std::string *prefix, const MqttValues &current,
                       MqttValues *out);
/* GET /api/mqtt, without the password. custom: saved from the page, not the firmware's values.
 * firmware: the firmware has a broker of its own; without one, MQTT is off until the page saves one. */
std::string mqtt_json(const MqttValues &v, bool custom, bool firmware);

/* POST /api/wifi. ssid: 1 to 32 bytes, no control characters. password: empty for an open
 * network, otherwise 8 to 63 printable ASCII characters or 64 hex digits, as WPA2 allows.
 * Returns nullptr, or a French error. */
static constexpr size_t SSID_MAX = 32;
const char *check_wifi(const std::string *ssid, const std::string *password);

struct WifiInfo {
  std::string name;  // the bridge's name: its access point, and <name>.local
  bool connected{false};
  std::string ssid;  // the network it is connected to
  std::string ip;    // its address there
};
/* GET /api/wifi, without the password. */
std::string wifi_json(const WifiInfo &w);

/* Added 2026-12-29: what the bridge did and saw, for the page's Log. In RAM: a restart
 * empties it, and the first entry then says why the C3 started. Each entry is the fields
 * of a JSON object, without braces; t counts seconds from the start. Main loop only. */
class Journal {
 public:
  static constexpr size_t SIZE = 50;
  static constexpr uint32_t MERGE_S = 3;  // one dial turn, many notches: one entry
  /* merge: replace the last entry instead, if it has the same key and is at most
   * MERGE_S old. Empty: always a new entry. */
  void add(uint32_t t, const std::string &fields, const std::string &merge = {});
  uint32_t version() const { return this->version_; }  // moves on every change
  /* "version":<n>,"entries":[oldest first] */
  std::string body() const;

 protected:
  struct Entry {
    uint32_t t{0};
    std::string fields;
    std::string merge;
  };
  Entry entries_[SIZE];
  uint32_t count_{0};  // entries ever added
  uint32_t version_{0};
};

/* {"now":<seconds since the start>,<body>} */
std::string journal_json(uint32_t now, const std::string &body);

/* The entries. reason: power, restart, crash, watchdog, brownout, reset or other.
 * source: web or mqtt. remote: the remote did it. */
std::string entry_start(const char *reason);
// error: nullptr when it went through, else why not (one of the bridge's messages).
// note (2026-12-31, a mode command that went through): "same", the lamp shows it already, or
// "wait", held as a possible echo (HaloMode::WAIT).
std::string entry_command(const char *source, const Command &cmd, const char *error, const char *note = nullptr);
// Added 2026-12-31: a held mode command, sent in the end (applied) or dropped as an echo.
std::string entry_held(int mode, bool applied);
std::string entry_pair(const char *source, const char *error);
std::string entry_zones(bool front, bool back, bool remote);
std::string entry_level(uint8_t field, int value);  // the remote's: FIELD_BRIGHTNESS or FIELD_TEMPERATURE
std::string entry_auto(bool on);
std::string entry_status(const std::string &status);
std::string entry_link(const char *link, bool up);  // link: wifi or mqtt
std::string entry_password();

struct State {
  int front{-1}, back{-1}, brightness{-1}, temperature{-1};  // HaloBridge::observed()
  int mode{-1};  // HaloBridge::mode() (added 2026-12-31)
  bool auto_mode{false};  // HaloBridge::lamp_auto(): only when the lamp said so
  bool radio{false};
  std::string status;
  bool mqtt{false};
  bool has_rssi{false};
  int rssi{0};
  uint32_t address{0};  // 0: none
  bool pairing{false};
  uint32_t uptime{0};   // seconds
  std::string user;
  bool default_password{false};  // the page must make the user change it
  uint32_t journal{0};            // Journal::version(): the page reloads the log when it moves (added 2026-12-29)
};

/* GET /api/state */
std::string state_json(const State &s);
/* {"ok":true} or {"ok":false,"error":"..."} */
std::string result_json(const char *error);

}  // namespace halo_web
}  // namespace esphome
