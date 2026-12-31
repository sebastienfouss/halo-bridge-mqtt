/* SPDX-License-Identifier: GPL-3.0-only */
/* Modified 2026-12-29: the Wi-Fi network, the access point, and the OTA password. */
#include "halo_web.h"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>

#include <esp_http_server.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "esphome/core/application.h"
#include "esphome/core/log.h"

#ifdef USE_MQTT
#include "esphome/components/mqtt/mqtt_client.h"
#endif
#ifdef USE_WIFI
#include "esphome/components/wifi/wifi_component.h"
#endif
#ifdef USE_CAPTIVE_PORTAL
#include "esphome/components/captive_portal/captive_portal.h"
#endif

namespace esphome {
namespace halo_web {

static const char *const TAG = "halo_web";

static constexpr uint32_t STATE_EVERY_MS = 250;
static constexpr uint32_t WAIT_MS = 1500;  // the page gives up after 3 s
static constexpr uint32_t WAIT_STEP_MS = 10;
static constexpr uint32_t REBOOT_DELAY_MS = 1000;  // lets the page's answer out first

namespace {

struct SavedPassword {
  char password[TEXT_MAX + 1];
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

// Status lines must be literals: httpd keeps the pointer until the response is sent.
void send_json(AsyncWebServerRequest *request, const char *status, const std::string &body) {
  auto *response = request->beginResponse(200, "application/json", body);
  if (status != nullptr)
    httpd_resp_set_status(*request, status);
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

void send_result(AsyncWebServerRequest *request, const char *status, const char *error) {
  send_json(request, error ? status : nullptr, result_json(error));
}

/* A page on another site could post a form here with the browser's saved
 * password. Browsers always send Origin on a POST; curl and home automation systems don't. */
bool same_origin(AsyncWebServerRequest *request) {
  auto origin = request->get_header("Origin");
  if (!origin.has_value())
    return true;
  auto host = request->get_header("Host");
  return host.has_value() && origin.value() == "http://" + host.value();
}

const std::string *param(AsyncWebServerRequest *request, const char *name, std::string *store) {
  AsyncWebParameter *p = request->getParam(name);
  if (p == nullptr)
    return nullptr;
  *store = p->value();
  return store;
}

uint32_t uptime_s() { return static_cast<uint32_t>(esp_timer_get_time() / 1000000); }

// Added 2026-12-29: why the C3 started, for the log's first entry.
const char *reset_reason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:
      return "power";
    case ESP_RST_SW:
      return "restart";  // a restart from the page or an update
    case ESP_RST_PANIC:
      return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      return "watchdog";
    case ESP_RST_BROWNOUT:
      return "brownout";
    case ESP_RST_EXT:
      return "reset";
    default:
      return "other";
  }
}

// One command, one entry, but one dragged slider on its own makes one entry too.
std::string merge_key(const char *source, const Command &cmd) {
  uint8_t n = 0, field = 0;
  for (uint8_t f = 0; f < FIELD_COUNT; f++) {
    if (cmd.has[f]) {
      n++;
      field = f;
    }
  }
  if (n != 1 || (field != FIELD_BRIGHTNESS && field != FIELD_TEMPERATURE))
    return {};
  return std::string(source) + ':' + FIELD_NAMES[field];
}

}  // namespace

void HaloWeb::setup() {
  this->load_password_();
  this->update_ota_password_();
  this->mqtt_ = this->mqtt_settings_->values();
  this->mqtt_custom_ = this->mqtt_settings_->custom();
  this->mqtt_firmware_ = this->mqtt_settings_->firmware_broker();
  this->note_(entry_start(reset_reason()));
  this->bridge_->set_on_report([this](uint8_t event, const halo_known_t &before, const halo_known_t &after) {
    this->on_lamp_report_(event, before, after);
  });
  this->mqtt_settings_->set_on_command([this](int field, int value, bool ok) { this->on_mqtt_command_(field, value, ok); });
  // Added 2026-12-31
  this->bridge_->set_on_held([this](int mode, bool applied) { this->note_(entry_held(mode, applied)); });
  this->publish_journal_();
  this->state_ = this->read_state_();
  this->wifi_ = this->read_wifi_();
  this->base_->set_auth_username(this->user_);
  this->base_->set_auth_password(this->password_);
  this->base_->init();
  this->base_->add_handler(this);  // behind the auth check, now that the credentials are set
}

void HaloWeb::load_password_() {
  this->password_pref_ = global_preferences->make_preference<SavedPassword>(fnv1_hash("halo_web_password_v1"));
  SavedPassword saved{};
  std::string password;
  if (this->reset_password_) {
    this->password_pref_.save(&saved);
    global_preferences->sync();
    ESP_LOGW(TAG, "Page password reset to the default: remove reset_password and flash again");
  } else if (this->password_pref_.load(&saved) && text_from(saved.password, &password) && !password.empty()) {
    this->using_default_ = false;
  }
  if (this->using_default_)
    password = this->default_password_;
  text_to(this->password_, password);
}

/* Added 2026-12-29. The access point's page has no password, and on a network it chose, the
 * C3 would send its MQTT login in clear. So the access point only opens while the C3 hasn't
 * reached its network since it started: with no network saved, or if it can't reach it. */
void HaloWeb::close_access_point_() {
#ifdef USE_WIFI
  auto *wifi = wifi::global_wifi_component;
  if (this->access_point_closed_ || wifi == nullptr || !wifi->is_connected())
    return;
  wifi->set_ap_timeout(0);  // 0: never
  this->access_point_closed_ = true;
  ESP_LOGI(TAG, "Connected: no access point until the next restart");
#endif
}

/* Added 2026-12-29. admin is known to everyone: while the page still has it, a random
 * password nobody knows refuses every update over the network. */
void HaloWeb::update_ota_password_() {
#ifdef USE_HALO_WEB_OTA
  if (this->ota_ == nullptr)
    return;
  if (!this->using_default_) {
    this->ota_->set_auth_password(this->password_);
    return;
  }
  char locked[33];
  for (int i = 0; i < 4; i++)
    snprintf(locked + 8 * i, 9, "%08" PRIx32, random_uint32());
  this->ota_->set_auth_password(locked);
#endif
}

bool SetupPage::canHandle(AsyncWebServerRequest *request) const {
#ifdef USE_CAPTIVE_PORTAL
  auto *portal = captive_portal::global_captive_portal;
  if (this->page_ == nullptr || portal == nullptr || !portal->is_active() || request->method() != HTTP_GET)
    return false;
  char buf[AsyncWebServerRequest::URL_BUF_SIZE];
  StringRef url = request->url_to(buf);
  return !(url == "/config.json") && !(url == "/wifisave");
#else
  return false;
#endif
}

// Any other URL too: the phones' captive portal checks then open this page.
void SetupPage::handleRequest(AsyncWebServerRequest *request) {
  auto *response = request->beginResponse(200, "text/html", this->page_, this->size_);
  response->addHeader("Content-Encoding", "gzip");
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

bool HaloWeb::canHandle(AsyncWebServerRequest *request) const {
#ifdef USE_CAPTIVE_PORTAL
  // When the access point opens after a failed start, its page comes after us in the
  // list, and the first handler that says yes gets the request.
  auto *portal = captive_portal::global_captive_portal;
  if (portal != nullptr && portal->is_active() && request->method() == HTTP_GET)
    return false;
#endif
  return true;
}

void HaloWeb::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Halo web page:\n"
                "  Port: %u\n"
                "  Page: %zu bytes gzipped\n"
                "  Auth: %s, user %s, %s password\n"
                "  OTA password: %s",
                this->base_->get_port(), this->page_size_,
#ifdef USE_WEBSERVER_AUTH_DIGEST
                "digest",
#else
                "basic",
#endif
                this->user_, this->using_default_ ? "default" : "own",
#ifdef USE_HALO_WEB_OTA
                // locked: random until the page password changes
                this->ota_ == nullptr ? "YAML" : this->using_default_ ? "locked" : "page"
#else
                "YAML"
#endif
  );
}

void HaloWeb::loop() {
  this->close_access_point_();
  bool answered = false;
  {
    LockGuard guard{this->lock_};
    if (this->queued_ && !this->done_) {
      this->error_ = this->carry_out_();
      this->done_ = true;
      answered = true;
    }
  }
  this->watch_();
  this->publish_journal_();  // before the state that gives its version
  uint32_t now = millis();
  if (answered || now - this->last_state_ >= STATE_EVERY_MS) {
    this->last_state_ = now;
    State s = this->read_state_();
    WifiInfo w = this->read_wifi_();
    LockGuard guard{this->lock_};
    this->state_ = std::move(s);
    this->wifi_ = std::move(w);
  }
}

// Called with lock_ held, on the main loop.
const char *HaloWeb::carry_out_() {
  switch (this->kind_) {
    case KIND_SET: {
      const char *error = this->apply_(this->cmd_);
      this->note_(entry_command("web", this->cmd_, error, this->mode_note_(this->cmd_)), merge_key("web", this->cmd_));
      return error;
    }
    case KIND_PAIR: {
      const char *error = this->pair_();
      this->note_(entry_pair("web", error));
      return error;
    }
    case KIND_PASSWORD: {
      const char *error = this->save_password_(this->new_password_);
      if (error == nullptr)
        this->note_(entry_password());
      std::fill(this->new_password_.begin(), this->new_password_.end(), '\0');
      this->new_password_.clear();
      return error;
    }
    case KIND_MQTT:
      return this->mqtt_settings_->save(&this->new_mqtt_);
    case KIND_MQTT_RESET:
      return this->mqtt_settings_->save(nullptr);
    case KIND_WIFI: {
      const char *error = this->save_wifi_(this->new_ssid_, this->new_password_);
      std::fill(this->new_password_.begin(), this->new_password_.end(), '\0');
      this->new_password_.clear();
      return error;
    }
  }
  return "Commande inconnue";
}

/* All fields go in the same pass, so front=0&back=0 leaves as a single SET.
 * A refused temperature comes after the zones of the same request were applied:
 * only a request that turns everything off and sets a temperature can hit that. */
const char *HaloWeb::apply_(const Command &cmd) {
  auto *b = this->bridge_;
  if (!b->online())
    return "Radio hors ligne : commande ignorée";
  if (!b->address())
    return "Aucune lampe appairée";
  if (!b->synced())
    return "Le pont attend encore l'état du S3";
  if (b->pairing())
    return "Appairage en cours : commande ignorée";
  for (uint8_t f = 0; f < FIELD_COUNT; f++) {
    if (!cmd.has[f])
      continue;
    if (!b->command(f, cmd.value[f])) {  // Modified 2026-12-31: the mode follows every command
      if (f == FIELD_TEMPERATURE)
        return "Allume une zone avant de régler la teinte";
      return f == FIELD_AUTO ? "Allume une zone avant de lancer Auto" : "Commande refusée par le pont";
    }
    ESP_LOGD(TAG, "%s = %d", FIELD_NAMES[f], cmd.value[f]);
  }
  return nullptr;
}

const char *HaloWeb::pair_() {
  this->bridge_->start_pairing();
  return this->bridge_->pairing() ? nullptr : "Radio hors ligne : appairage impossible";
}

const char *HaloWeb::save_password_(const std::string &password) {
  SavedPassword saved{};
  text_to(saved.password, password);
  if (!this->password_pref_.save(&saved) || !global_preferences->sync())
    return "Impossible d'enregistrer le mot de passe";
  text_to(this->password_, password);  // the httpd task is parked in run_(): nobody is reading it
  this->using_default_ = false;
  this->update_ota_password_();
  ESP_LOGI(TAG, "Page password changed");
  return nullptr;
}

/* Added 2026-12-29. ESPHome keeps the network in its preferences and uses it from the next
 * start on. While connected it would stay on the old one: restart. If the new network
 * can't be reached, the access point opens again (close_access_point_()). */
const char *HaloWeb::save_wifi_(const std::string &ssid, const std::string &password) {
#ifdef USE_WIFI
  auto *wifi = wifi::global_wifi_component;
  if (wifi != nullptr) {
    wifi->save_wifi_sta(ssid.c_str(), password.c_str());
    ESP_LOGI(TAG, "Wi-Fi network saved, restarting");
    this->set_timeout("reboot", REBOOT_DELAY_MS, []() { App.safe_reboot(); });
    return nullptr;
  }
#endif
  return "Ce firmware n'a pas de Wi-Fi";
}

WifiInfo HaloWeb::read_wifi_() {
  WifiInfo w;
  w.name = App.get_name();
#ifdef USE_WIFI
  auto *wifi = wifi::global_wifi_component;
  if (wifi != nullptr && wifi->is_connected()) {
    w.connected = true;
    char ssid[wifi::SSID_BUFFER_SIZE] = {};
    w.ssid = wifi->wifi_ssid_to(ssid);
    char ip[network::IP_ADDRESS_BUFFER_SIZE];
    for (auto &address : wifi->get_ip_addresses()) {
      if (address.is_ip4()) {
        w.ip = address.str_to(ip);
        break;
      }
    }
  }
#endif
  return w;
}

/* Added 2026-12-29: the log. note_() only touches journal_, which only the main loop
 * uses; publish_journal_() hands a copy to the httpd task. */
void HaloWeb::note_(const std::string &fields, const std::string &merge) {
  this->journal_.add(uptime_s(), fields, merge);
}

void HaloWeb::publish_journal_() {
  const uint32_t version = this->journal_.version();
  {
    LockGuard guard{this->lock_};
    if (version == this->state_.journal && !this->journal_body_.empty())
      return;
  }
  std::string body = this->journal_.body();
  LockGuard guard{this->lock_};
  this->journal_body_ = std::move(body);
  this->state_.journal = version;
}

void HaloWeb::on_lamp_report_(uint8_t event, const halo_known_t &before, const halo_known_t &after) {
  auto *b = this->bridge_;
  const bool remote = event == HALO_WIRE_EVENT_REMOTE || event == HALO_WIRE_EVENT_CANCELLED;
  const int front = b->observed(FIELD_FRONT), back = b->observed(FIELD_BACK);
  if (front >= 0 && back >= 0 && (front != this->logged_front_ || back != this->logged_back_)) {
    this->note_(entry_zones(front, back, remote));
    this->logged_front_ = front;
    this->logged_back_ = back;
  }
  if (!remote)
    return;  // the bridge's own reads: Auto moves the levels all the time
  const int brightness = b->observed(FIELD_BRIGHTNESS);
  if (after.brightness_known && brightness > 0 &&
      (!before.brightness_known || before.lamp.brightness != after.lamp.brightness))
    this->note_(entry_level(FIELD_BRIGHTNESS, brightness), "remote:brightness");
  const int temperature = b->observed(FIELD_TEMPERATURE);
  if (after.temperature_known && temperature > 0 &&
      (!before.temperature_known || before.lamp.temperature != after.lamp.temperature))
    this->note_(entry_level(FIELD_TEMPERATURE, temperature), "remote:temperature");
}

void HaloWeb::on_mqtt_command_(int field, int value, bool ok) {
  if (field < 0) {
    this->note_(entry_pair("mqtt", ok ? nullptr : "Radio hors ligne : appairage impossible"));
    return;
  }
  if (field >= FIELD_COUNT)
    return;
  Command cmd;
  cmd.has[field] = true;
  cmd.value[field] = value;
  this->note_(entry_command("mqtt", cmd, ok ? nullptr : "Commande refusée par le pont", this->mode_note_(cmd)),
              merge_key("mqtt", cmd));
}

// Added 2026-12-31: what came of a mode command that went through, for the log.
const char *HaloWeb::mode_note_(const Command &cmd) const {
  if (!cmd.has[FIELD_MODE])
    return nullptr;
  switch (this->bridge_->mode_outcome()) {
    case halo_bridge::HaloMode::SAME:
      return "same";
    case halo_bridge::HaloMode::WAIT:
      return "wait";
    default:
      return nullptr;
  }
}

// What has no report of its own: Auto, the status, the links.
void HaloWeb::watch_() {
  auto *b = this->bridge_;
  const int auto_mode = b->observed(FIELD_AUTO);
  if (auto_mode >= 0 && auto_mode != this->logged_auto_) {
    this->note_(entry_auto(auto_mode == 1));
    this->logged_auto_ = auto_mode;
  }
  if (b->status_text() != this->logged_status_) {
    this->logged_status_ = b->status_text();
    this->note_(entry_status(this->logged_status_));
  }
#ifdef USE_WIFI
  const bool wifi = wifi::global_wifi_component != nullptr && wifi::global_wifi_component->is_connected();
  if (wifi != this->logged_wifi_) {
    this->logged_wifi_ = wifi;
    this->note_(entry_link("wifi", wifi));
  }
#endif
#ifdef USE_MQTT
  const bool mqtt = mqtt::global_mqtt_client != nullptr && mqtt::global_mqtt_client->is_connected();
  if (mqtt != this->logged_mqtt_) {
    this->logged_mqtt_ = mqtt;
    this->note_(entry_link("mqtt", mqtt));
  }
#endif
}

State HaloWeb::read_state_() {
  State s;
  auto *b = this->bridge_;
  s.front = b->observed(FIELD_FRONT);
  s.back = b->observed(FIELD_BACK);
  s.brightness = b->observed(FIELD_BRIGHTNESS);
  s.temperature = b->observed(FIELD_TEMPERATURE);
  s.auto_mode = b->lamp_auto();
  s.mode = b->mode();  // Added 2026-12-31
  s.radio = b->online();
  s.status = b->status_text();
  s.address = b->address();
  s.pairing = b->pairing();
#ifdef USE_MQTT
  s.mqtt = mqtt::global_mqtt_client != nullptr && mqtt::global_mqtt_client->is_connected();
#endif
#ifdef USE_WIFI
  if (wifi::global_wifi_component != nullptr) {
    int8_t rssi = wifi::global_wifi_component->wifi_rssi();
    s.has_rssi = rssi != wifi::WIFI_RSSI_DISCONNECTED;
    s.rssi = rssi;
  }
#endif
  s.uptime = uptime_s();
  s.journal = this->journal_.version();
  s.user = this->user_;
  s.default_password = this->using_default_;
  return s;
}

void HaloWeb::handleRequest(AsyncWebServerRequest *request) {
  char buf[AsyncWebServerRequest::URL_BUF_SIZE];
  StringRef url = request->url_to(buf);
  const bool get = request->method() == HTTP_GET;
  const bool post = request->method() == HTTP_POST;

  if (url == "/" || url == "/index.html") {
    if (!get)
      return send_result(request, "405 Method Not Allowed", "Utilise GET");
    auto *response = request->beginResponse(200, "text/html", this->page_, this->page_size_);
    response->addHeader("Content-Encoding", "gzip");
    response->addHeader("Cache-Control", "no-cache");
    request->send(response);
    return;
  }
  if (url == "/api/state") {
    if (!get)
      return send_result(request, "405 Method Not Allowed", "Utilise GET");
    State s;
    {
      LockGuard guard{this->lock_};
      s = this->state_;
    }
    return send_json(request, nullptr, state_json(s));
  }
  if (url == "/api/journal") {  // added 2026-12-29
    if (!get)
      return send_result(request, "405 Method Not Allowed", "Utilise GET");
    std::string body;
    {
      LockGuard guard{this->lock_};
      body = this->journal_body_;
    }
    return send_json(request, nullptr, journal_json(uptime_s(), body));
  }
  const bool readable = url == "/api/mqtt" || url == "/api/wifi";
  const bool known = readable || url == "/api/set" || url == "/api/pair" || url == "/api/password";
  if (!known)
    return send_result(request, "404 Not Found", "Adresse inconnue");
  if (!post && !(get && readable))
    return send_result(request, "405 Method Not Allowed", "Utilise POST");
  if (post && !same_origin(request))
    return send_result(request, "403 Forbidden", "Requête venue d'un autre site : refusée");
  if (url == "/api/password")
    return this->handle_password_(request);

  // The rest waits for a password of the user's own: admin/admin is known to everyone.
  bool using_default;
  {
    LockGuard guard{this->lock_};
    using_default = this->using_default_;
  }
  if (using_default)
    return send_result(request, "403 Forbidden", "Change d'abord le mot de passe par défaut de la page");

  if (url == "/api/mqtt") {
    if (get) {
      MqttValues v;
      bool custom;
      {
        LockGuard guard{this->lock_};
        v = this->mqtt_;
        custom = this->mqtt_custom_;
      }
      return send_json(request, nullptr, mqtt_json(v, custom, this->mqtt_firmware_));
    }
    return this->handle_mqtt_(request);
  }
  if (url == "/api/wifi") {
    if (get) {
      WifiInfo w;
      {
        LockGuard guard{this->lock_};
        w = this->wifi_;
      }
      return send_json(request, nullptr, wifi_json(w));
    }
    return this->handle_wifi_(request);
  }
  if (url == "/api/pair")
    return send_result(request, "409 Conflict", this->run_(KIND_PAIR));
  this->handle_set_(request);
}

void HaloWeb::handle_set_(AsyncWebServerRequest *request) {
  std::string values[FIELD_COUNT];
  const std::string *raw[FIELD_COUNT] = {};
  for (uint8_t f = 0; f < FIELD_COUNT; f++)
    raw[f] = param(request, FIELD_NAMES[f], &values[f]);
  Command cmd;
  if (const char *error = parse_command(raw, &cmd))
    return send_result(request, "400 Bad Request", error);
  send_result(request, "409 Conflict", this->run_(KIND_SET, cmd));
}

void HaloWeb::handle_password_(AsyncWebServerRequest *request) {
  std::string password;
  if (param(request, "password", &password) == nullptr)
    return send_result(request, "400 Bad Request", "Mot de passe manquant");
  if (const char *error = check_new_password(password, this->default_password_))
    return send_result(request, "400 Bad Request", error);
  send_result(request, "409 Conflict", this->run_(KIND_PASSWORD, {}, password));
  std::fill(password.begin(), password.end(), '\0');
}

void HaloWeb::handle_mqtt_(AsyncWebServerRequest *request) {
  std::string reset;
  if (param(request, "reset", &reset) != nullptr && reset == "1")
    return send_result(request, "409 Conflict", this->run_(KIND_MQTT_RESET));
  std::string broker, port, username, password, prefix;
  MqttValues current, next;
  {
    LockGuard guard{this->lock_};
    current = this->mqtt_;
  }
  const char *error =
      parse_mqtt(param(request, "broker", &broker), param(request, "port", &port), param(request, "username", &username),
                 param(request, "password", &password), param(request, "prefix", &prefix), current, &next);
  std::fill(password.begin(), password.end(), '\0');
  if (error != nullptr)
    return send_result(request, "400 Bad Request", error);
  send_result(request, "409 Conflict", this->run_(KIND_MQTT, {}, {}, next));
}

void HaloWeb::handle_wifi_(AsyncWebServerRequest *request) {
  std::string ssid, password;
  const std::string *s = param(request, "ssid", &ssid);
  const std::string *p = param(request, "password", &password);
  const char *error = check_wifi(s, p);
  if (error == nullptr)
    error = this->run_(KIND_WIFI, {}, password, {}, ssid);
  std::fill(password.begin(), password.end(), '\0');
  send_result(request, "400 Bad Request", error);
}

/* Hands the command to loop() and waits for its answer. One request at a time: httpd has a single task. */
const char *HaloWeb::run_(Kind kind, const Command &cmd, const std::string &password, const MqttValues &mqtt,
                          const std::string &ssid) {
  {
    LockGuard guard{this->lock_};
    if (this->queued_)
      return "Le pont traite déjà une commande, réessaie";
    this->kind_ = kind;
    this->cmd_ = cmd;
    this->new_password_ = password;
    this->new_mqtt_ = mqtt;
    this->new_ssid_ = ssid;
    this->error_ = nullptr;
    this->done_ = false;
    this->queued_ = true;
  }
  for (uint32_t waited = 0; waited < WAIT_MS; waited += WAIT_STEP_MS) {
    vTaskDelay(pdMS_TO_TICKS(WAIT_STEP_MS));
    LockGuard guard{this->lock_};
    if (this->done_) {
      this->queued_ = false;
      return this->error_;
    }
  }
  // Too late: take it back, so it can't go out after we've said it didn't.
  LockGuard guard{this->lock_};
  bool done = this->done_;
  this->queued_ = false;
  this->new_password_.clear();
  return done ? this->error_ : "Le pont n'a pas traité la commande à temps : rien n'a été fait";
}

}  // namespace halo_web
}  // namespace esphome
