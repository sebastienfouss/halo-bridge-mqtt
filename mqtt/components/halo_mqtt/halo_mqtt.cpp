/* SPDX-License-Identifier: GPL-3.0-only */
/* Modified 2026-12-29: no broker, no MQTT. */
#include "halo_mqtt.h"

#include <algorithm>
#include <cstring>

#include "esphome/core/application.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/components/mqtt/mqtt_client.h"
#ifdef USE_WIFI
#include "esphome/components/wifi/wifi_component.h"
#endif

namespace esphome {
namespace halo_mqtt {

static const char *const TAG = "halo_mqtt";

static constexpr uint32_t PUBLISH_EVERY_MS = 300;  // the YAML's interval
static constexpr uint32_t RSSI_EVERY_MS = 60000;   // the wifi_signal sensor's update_interval
static constexpr uint32_t REBOOT_DELAY_MS = 1000;  // lets the page's answer out first
static constexpr uint8_t VERSION = 1;

namespace {

struct Saved {
  uint8_t version;  // 0: nothing saved, use the firmware's values
  uint16_t port;
  char broker[BROKER_MAX + 1];
  char username[TEXT_MAX + 1];
  char password[TEXT_MAX + 1];
  char prefix[TEXT_MAX + 1];
};

template<size_t N> bool text_from(const char (&buf)[N], std::string *out) {
  if (memchr(buf, 0, N) == nullptr)
    return false;
  *out = buf;
  return true;
}
template<size_t N> void text_to(char (&buf)[N], const std::string &s) {
  memset(buf, 0, N);
  memcpy(buf, s.data(), std::min(s.size(), N - 1));
}

}  // namespace

void HaloMqtt::setup() {
  this->pref_ = global_preferences->make_preference<Saved>(fnv1_hash("halo_mqtt_settings_v1"));
  this->values_ = this->firmware_;
  Saved saved{};
  MqttValues v;
  if (this->pref_.load(&saved) && saved.version == VERSION && saved.port != 0 && text_from(saved.broker, &v.broker) &&
      host_name(v.broker) && text_from(saved.username, &v.username) && text_from(saved.password, &v.password) &&
      text_from(saved.prefix, &v.prefix) && topic_prefix(v.prefix)) {
    v.port = saved.port;
    this->values_ = v;
    this->custom_ = true;
  }

  auto *client = mqtt::global_mqtt_client;
  // No broker in the firmware (the shared image) and none saved: MQTT stays off. The
  // client reads this in its setup(), which comes after ours.
  client->set_enable_on_boot(!this->values_.broker.empty());
  if (this->custom_) {
    client->set_broker_address(this->values_.broker);
    client->set_broker_port(this->values_.port);
    client->set_username(this->values_.username);
    client->set_password(this->values_.password);
  }
  client->set_topic_prefix(this->values_.prefix, "");
  const std::string available = this->topic_("available");
  client->set_birth_message({available, "1", 0, true});
  client->set_last_will({available, "0", 0, true});
  client->set_shutdown_message({available, "0", 0, true});

  // The client calls these from its loop(), on the main loop, like the YAML's on_message.
  for (size_t i = 0; i < SET_TOPIC_COUNT; i++) {
    client->subscribe(this->topic_(SET_TOPICS[i].suffix),
                      [this, i](const std::string &, const std::string &payload) { this->on_set_(i, payload); });
  }
  client->subscribe(this->topic_("pair"), [this](const std::string &, const std::string &payload) {
    if (payload != "1")
      return;
    this->bridge_->start_pairing();
    if (this->on_command_)
      this->on_command_(-1, 1, this->bridge_->pairing());
  });
}

void HaloMqtt::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Halo MQTT:\n"
                "  Prefix: %s\n"
                "  Broker: %s, port %u\n"
                "  Settings: %s",
                this->values_.prefix.c_str(),
                this->values_.broker.empty() ? "none, MQTT off" : this->values_.broker.c_str(), this->values_.port,
                this->custom_ ? "from the web page" : "firmware");
}

void HaloMqtt::on_set_(size_t i, const std::string &payload) {
  const SetTopic &t = SET_TOPICS[i];
  int value;
  if (!parse_value(payload, t.lo, t.hi, &value))
    return;
  const bool ok = this->bridge_->command(t.field, value);  // Modified 2026-12-31: mode/set too
  if (!ok)
    ESP_LOGW("halo", "Commande %s ignoree", t.suffix);
  if (this->on_command_)
    this->on_command_(t.field, value, ok);
  this->refresh_all_ = true;
}

void HaloMqtt::loop() {
  auto *client = mqtt::global_mqtt_client;
  const bool connected = client->is_connected();
  if (connected && !this->was_connected_) {  // the YAML's on_connect
    this->refresh_all_ = true;
    this->rssi_due_ = true;
  }
  this->was_connected_ = connected;
  const uint32_t now = millis();
  if (now - this->last_rssi_ >= RSSI_EVERY_MS) {
    this->last_rssi_ = now;
    this->rssi_due_ = true;
  }
  if (!connected || this->restarting_)
    return;

#ifdef USE_WIFI
  if (this->rssi_due_) {
    this->rssi_due_ = false;
    int8_t rssi = wifi::global_wifi_component->wifi_rssi();
    if (rssi != wifi::WIFI_RSSI_DISCONNECTED)
      client->publish(this->topic_("rssi"), std::to_string(rssi), 0, true);
  }
#endif

  if (now - this->last_publish_ < PUBLISH_EVERY_MS)
    return;
  this->last_publish_ = now;
  bool retry = false;
  for (size_t i = 0; i < STATE_TOPIC_COUNT; i++) {
    std::string value;
    if (i == 4)
      value = this->bridge_->online() ? "1" : "0";
    else if (i == 5)
      value = this->bridge_->status_text();
    else if (i == 7) {  // Added 2026-12-31
      const int mode = this->bridge_->mode();
      // After a start, the retained one stays until the bridge knows: a controller would show -1
      // as off, and its echo would turn the lamp off once the bridge is ready.
      if (mode < 0 && !this->mode_known_)
        continue;
      this->mode_known_ |= mode >= 0;
      value = std::to_string(mode);
    }
    else  // 0 to 3, and 6: auto/state (added 2026-12-28)
      value = std::to_string(this->bridge_->observed(i < 4 ? static_cast<int>(i) : 4));
    if (this->refresh_all_ || this->previous_[i] != value) {
      if (client->publish(this->topic_(STATE_TOPICS[i]), value, 1, true))
        this->previous_[i] = value;
      else
        retry = true;
    }
  }
  this->refresh_all_ = retry;
}

const char *HaloMqtt::save(const MqttValues *values) {
  Saved saved{};
  if (values != nullptr) {
    saved.version = VERSION;
    saved.port = values->port;
    text_to(saved.broker, values->broker);
    text_to(saved.username, values->username);
    text_to(saved.password, values->password);
    text_to(saved.prefix, values->prefix);
  }
  if (!this->pref_.save(&saved) || !global_preferences->sync())
    return "Impossible d'enregistrer les réglages MQTT";
  const MqttValues &next = values != nullptr ? *values : this->firmware_;
  auto *client = mqtt::global_mqtt_client;
  this->restarting_ = true;  // nothing more under the old prefix
  if (next.prefix != this->values_.prefix && client->is_connected()) {
    // Old retained states would look live to whoever still reads them. available
    // goes to 0 there with the shutdown message.
    const std::string none;  // an empty retained message deletes the retained one
    for (const char *t : STATE_TOPICS)
      client->publish(this->topic_(t), none, 1, true);
    client->publish(this->topic_("rssi"), none, 1, true);
  }
  ESP_LOGI(TAG, "MQTT settings %s, restarting", values != nullptr ? "saved" : "back to the firmware's");
  this->set_timeout("reboot", REBOOT_DELAY_MS, []() { App.safe_reboot(); });
  return nullptr;
}

}  // namespace halo_mqtt
}  // namespace esphome
