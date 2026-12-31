/* SPDX-License-Identifier: GPL-3.0-only */
/* Added 2026-12-27: serves web/index.html and its small JSON API on the C3.
 * 2026-12-29: the Wi-Fi network, the access point, and the OTA password. */
#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "esphome/components/web_server_base/web_server_base.h"
#include "esphome/components/halo_bridge/halo_bridge.h"
#include "esphome/components/halo_mqtt/halo_mqtt.h"

#ifdef USE_HALO_WEB_OTA
#include "esphome/components/esphome/ota/ota_esphome.h"
#endif

#include "halo_web_logic.h"

namespace esphome {
namespace halo_web {

/* HTTP requests run on the httpd task. They never touch HaloBridge, the MQTT client or
 * the preferences: a command is handed to loop(), which carries it out, and the request
 * waits for the answer. The state they read is a copy that loop() refreshes. */
/* Added 2026-12-29: the page of the bridge's own network, in place of ESPHome's. Every
 * GET while that network is open, except the two ESPHome still answers: the network
 * list (/config.json) and the save (/wifisave). Added without auth, ahead of the portal. */
class SetupPage : public AsyncWebHandler {
 public:
  void set_page(const uint8_t *page, size_t size) {
    this->page_ = page;
    this->size_ = size;
  }
  bool canHandle(AsyncWebServerRequest *request) const override;
  void handleRequest(AsyncWebServerRequest *request) override;

 protected:
  const uint8_t *page_{nullptr};
  size_t size_{0};
};

class HaloWeb : public Component, public AsyncWebHandler {
 public:
  explicit HaloWeb(web_server_base::WebServerBase *base) : base_(base) {}
  // Added 2026-12-29: the page of the bridge's own network.
  void set_setup_page(const uint8_t *page, size_t size) { this->setup_page_.set_page(page, size); }
  SetupPage *setup_page() { return &this->setup_page_; }
  void set_bridge(halo_bridge::HaloBridge *bridge) { this->bridge_ = bridge; }
  void set_page(const uint8_t *gzipped, size_t size) {
    this->page_ = gzipped;
    this->page_size_ = size;
  }
  void set_default_login(const char *user, const char *password) {
    this->user_ = user;
    this->default_password_ = password;
  }
  void set_reset_password(bool reset) { this->reset_password_ = reset; }
  void set_mqtt(halo_mqtt::HaloMqtt *mqtt) { this->mqtt_settings_ = mqtt; }
#ifdef USE_HALO_WEB_OTA
  // Updates over the network take the page's password (admin refuses them all).
  void set_ota(::esphome::ESPHomeOTAComponent *ota) { this->ota_ = ota; }
#endif

  void setup() override;
  void loop() override;
  void dump_config() override;
  // After HaloMqtt (WIFI), which loads the MQTT settings shown here.
  float get_setup_priority() const override { return setup_priority::WIFI - 1.0f; }

  // Every path: the auth check in front of us then covers them all, 404s included.
  // Except the GETs the access point's own page answers while it is open.
  bool canHandle(AsyncWebServerRequest *request) const override;
  void handleRequest(AsyncWebServerRequest *request) override;

 protected:
  enum Kind : uint8_t { KIND_SET, KIND_PAIR, KIND_PASSWORD, KIND_MQTT, KIND_MQTT_RESET, KIND_WIFI };

  // httpd task
  void handle_set_(AsyncWebServerRequest *request);
  void handle_password_(AsyncWebServerRequest *request);
  void handle_mqtt_(AsyncWebServerRequest *request);
  void handle_wifi_(AsyncWebServerRequest *request);
  // password: the page's new password, or the Wi-Fi network's with KIND_WIFI.
  const char *run_(Kind kind, const Command &cmd = {}, const std::string &password = {},
                   const MqttValues &mqtt = {}, const std::string &ssid = {});
  // main loop
  void load_password_();
  const char *carry_out_();
  const char *apply_(const Command &cmd);
  const char *mode_note_(const Command &cmd) const;  // Added 2026-12-31
  const char *pair_();
  const char *save_password_(const std::string &password);
  const char *save_wifi_(const std::string &ssid, const std::string &password);
  void update_ota_password_();
  void close_access_point_();
  State read_state_();
  WifiInfo read_wifi_();
  // The log (added 2026-12-29), main loop.
  void note_(const std::string &fields, const std::string &merge = {});
  void on_lamp_report_(uint8_t event, const halo_known_t &before, const halo_known_t &after);
  void on_mqtt_command_(int field, int value, bool ok);
  void watch_();
  void publish_journal_();

  web_server_base::WebServerBase *base_;
  halo_bridge::HaloBridge *bridge_{nullptr};
  const uint8_t *page_{nullptr};
  size_t page_size_{0};
  const char *user_{"admin"};
  std::string default_password_{"admin"};
  bool reset_password_{false};
  halo_mqtt::HaloMqtt *mqtt_settings_{nullptr};
  ESPPreferenceObject password_pref_;
  uint32_t last_state_{0};
#ifdef USE_HALO_WEB_OTA
  ::esphome::ESPHomeOTAComponent *ota_{nullptr};
#endif
  bool access_point_closed_{false};  // connected once since the restart: no access point until the next one
  Journal journal_;
  int logged_front_{-1}, logged_back_{-1};  // the zones the log last gave
  int logged_auto_{0};
  std::string logged_status_;
  bool logged_wifi_{false}, logged_mqtt_{false};

  /* What the auth check compares against. Written by loop() only while the one httpd
   * task is parked in run_(), so it is never read half-written. */
  char password_[TEXT_MAX + 1]{};

  Mutex lock_;  // guards everything below
  State state_;
  bool queued_{false};  // a request waits for loop()
  bool done_{false};    // loop() has answered it
  Kind kind_{KIND_SET};
  Command cmd_;
  std::string new_password_;
  MqttValues new_mqtt_;
  std::string new_ssid_;
  const char *error_{nullptr};  // loop()'s answer: nullptr or a string literal
  bool using_default_{true};    // still the default password: only the password can change
  MqttValues mqtt_;             // the settings in use: they only change with a restart
  bool mqtt_custom_{false};
  bool mqtt_firmware_{false};   // the firmware has a broker
  WifiInfo wifi_;
  std::string journal_body_;  // Journal::body() for the httpd task
  SetupPage setup_page_;
};

}  // namespace halo_web
}  // namespace esphome
