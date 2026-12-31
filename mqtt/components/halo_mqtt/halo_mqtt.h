/* SPDX-License-Identifier: GPL-3.0-only */
/* Added 2026-12-27: the MQTT topics under a prefix the web page can change.
 * Replaces the on_message, on_connect, interval and wifi_signal parts of the YAML,
 * with the same topics, payloads, QoS and retain flags. */
#pragma once

#include <functional>
#include <string>

#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#include "esphome/components/halo_bridge/halo_bridge.h"

#include "halo_mqtt_logic.h"

namespace esphome {
namespace halo_mqtt {

class HaloMqtt : public Component {
 public:
  void set_bridge(halo_bridge::HaloBridge *bridge) { this->bridge_ = bridge; }
  /* Added 2026-12-29 for the page's log: each command taken from MQTT, field -1 for
   * pairing. Main loop. */
  using CommandCallback = std::function<void(int field, int value, bool ok)>;
  void set_on_command(CommandCallback callback) { this->on_command_ = std::move(callback); }
  void set_firmware(const char *broker, uint16_t port, const char *username, const char *password,
                    const char *prefix) {
    this->firmware_ = {broker, port, username, password, prefix};
  }

  void setup() override;
  void loop() override;
  void dump_config() override;
  // Before the MQTT client (AFTER_WIFI) connects: the ESP-IDF client reads its settings only once, then.
  float get_setup_priority() const override { return setup_priority::WIFI; }

  // Main loop only.
  const MqttValues &values() const { return this->values_; }
  bool custom() const { return this->custom_; }  // saved from the page, not the firmware's
  // Added 2026-12-29: the shared image has none, and MQTT stays off until the page saves one.
  bool firmware_broker() const { return !this->firmware_.broker.empty(); }
  /* Saves new settings (nullptr: back to the firmware's) and restarts a second later. */
  const char *save(const MqttValues *values);

 protected:
  std::string topic_(const char *suffix) const { return this->values_.prefix + "/" + suffix; }
  void on_set_(size_t i, const std::string &payload);

  halo_bridge::HaloBridge *bridge_{nullptr};
  CommandCallback on_command_;
  MqttValues firmware_, values_;
  bool custom_{false};
  ESPPreferenceObject pref_;
  std::string previous_[STATE_TOPIC_COUNT];
  bool refresh_all_{true};  // the YAML's refresh_all global
  bool was_connected_{false};
  bool rssi_due_{true};
  bool restarting_{false};
  bool mode_known_{false};  // mode/state had a value since the start (added 2026-12-31)
  uint32_t last_publish_{0}, last_rssi_{0};
};

}  // namespace halo_mqtt
}  // namespace esphome
