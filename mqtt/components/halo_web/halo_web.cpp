/* SPDX-License-Identifier: GPL-3.0-only */
#include "halo_web.h"

#include <algorithm>
#include <cstring>

#include <esp_http_server.h>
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

namespace esphome {
namespace halo_web {

static const char *const TAG = "halo_web";

static constexpr uint32_t STATE_EVERY_MS = 250;
static constexpr uint32_t WAIT_MS = 1500;  // the page gives up after 3 s
static constexpr uint32_t WAIT_STEP_MS = 10;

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

}  // namespace

void HaloWeb::setup() {
  this->load_password_();
  this->mqtt_ = this->mqtt_settings_->values();
  this->mqtt_custom_ = this->mqtt_settings_->custom();
  this->state_ = this->read_state_();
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

void HaloWeb::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Halo web page:\n"
                "  Port: %u\n"
                "  Page: %zu bytes gzipped\n"
                "  Auth: %s, user %s, %s password",
                this->base_->get_port(), this->page_size_,
#ifdef USE_WEBSERVER_AUTH_DIGEST
                "digest",
#else
                "basic",
#endif
                this->user_, this->using_default_ ? "default" : "own");
}

void HaloWeb::loop() {
  bool answered = false;
  {
    LockGuard guard{this->lock_};
    if (this->queued_ && !this->done_) {
      this->error_ = this->carry_out_();
      this->done_ = true;
      answered = true;
    }
  }
  uint32_t now = millis();
  if (answered || now - this->last_state_ >= STATE_EVERY_MS) {
    this->last_state_ = now;
    State s = this->read_state_();
    LockGuard guard{this->lock_};
    this->state_ = std::move(s);
  }
}

// Called with lock_ held, on the main loop.
const char *HaloWeb::carry_out_() {
  switch (this->kind_) {
    case KIND_SET:
      return this->apply_(this->cmd_);
    case KIND_PAIR:
      return this->pair_();
    case KIND_PASSWORD: {
      const char *error = this->save_password_(this->new_password_);
      std::fill(this->new_password_.begin(), this->new_password_.end(), '\0');
      this->new_password_.clear();
      return error;
    }
    case KIND_MQTT:
      return this->mqtt_settings_->save(&this->new_mqtt_);
    case KIND_MQTT_RESET:
      return this->mqtt_settings_->save(nullptr);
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
    if (!b->apply_level(f, cmd.value[f])) {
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
  ESP_LOGI(TAG, "Page password changed");
  return nullptr;
}

State HaloWeb::read_state_() {
  State s;
  auto *b = this->bridge_;
  s.front = b->observed(FIELD_FRONT);
  s.back = b->observed(FIELD_BACK);
  s.brightness = b->observed(FIELD_BRIGHTNESS);
  s.temperature = b->observed(FIELD_TEMPERATURE);
  s.auto_mode = b->lamp_auto();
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
  s.uptime = static_cast<uint32_t>(esp_timer_get_time() / 1000000);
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
  const bool known = url == "/api/set" || url == "/api/pair" || url == "/api/password" || url == "/api/mqtt";
  if (!known)
    return send_result(request, "404 Not Found", "Adresse inconnue");
  if (!post && !(get && url == "/api/mqtt"))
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
      return send_json(request, nullptr, mqtt_json(v, custom));
    }
    return this->handle_mqtt_(request);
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

/* Hands the command to loop() and waits for its answer. One request at a time: httpd has a single task. */
const char *HaloWeb::run_(Kind kind, const Command &cmd, const std::string &password, const MqttValues &mqtt) {
  {
    LockGuard guard{this->lock_};
    if (this->queued_)
      return "Le pont traite déjà une commande, réessaie";
    this->kind_ = kind;
    this->cmd_ = cmd;
    this->new_password_ = password;
    this->new_mqtt_ = mqtt;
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
