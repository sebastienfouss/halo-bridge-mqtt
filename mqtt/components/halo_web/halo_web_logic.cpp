/* SPDX-License-Identifier: GPL-3.0-only */
#include "halo_web_logic.h"

#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace esphome {
namespace halo_web {

using halo_mqtt::host_name;
using halo_mqtt::printable_ascii;
using halo_mqtt::topic_prefix;

const char *const FIELD_NAMES[FIELD_COUNT] = {"front", "back", "brightness", "temperature", "auto", "mode"};

namespace {
struct Range {
  int lo, hi;
  const char *error;
};
const Range RANGES[FIELD_COUNT] = {
    {0, 1, "front doit valoir 0 ou 1"},
    {0, 1, "back doit valoir 0 ou 1"},
    {1, 100, "brightness doit être un entier de 1 à 100"},
    {2700, 6500, "temperature doit être un entier de 2700 à 6500"},
    {0, 1, "auto doit valoir 0 ou 1"},
    {0, 7, "mode doit être un entier de 0 à 7"},  // Added 2026-12-31
};

void append_escaped(std::string &out, const std::string &s) {
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') {
      out += '\\';
      out += static_cast<char>(c);
    } else if (c < 0x20) {
      char buf[8];
      snprintf(buf, sizeof buf, "\\u%04x", c);
      out += buf;
    } else {
      out += static_cast<char>(c);
    }
  }
}

void append_string(std::string &out, const char *key, const std::string &value) {
  out += '"';
  out += key;
  out += "\":\"";
  append_escaped(out, value);
  out += '"';
}

}  // namespace

const char *parse_command(const std::string *const raw[FIELD_COUNT], Command *cmd) {
  *cmd = {};
  bool any = false;
  for (uint8_t f = 0; f < FIELD_COUNT; f++) {
    if (raw[f] == nullptr)
      continue;
    if (!parse_value(*raw[f], RANGES[f].lo, RANGES[f].hi, &cmd->value[f])) {
      *cmd = {};  // all or nothing
      return RANGES[f].error;
    }
    cmd->has[f] = true;
    any = true;
  }
  if (!any)
    return "Aucun réglage reconnu : front, back, brightness, temperature, auto ou mode";
  if (cmd->has[FIELD_AUTO] && (cmd->has[FIELD_BRIGHTNESS] || cmd->has[FIELD_TEMPERATURE])) {
    *cmd = {};
    return "auto ne se combine ni avec brightness ni avec temperature";
  }
  if (cmd->has[FIELD_MODE]) {  // Added 2026-12-31: it says the zones and Auto already
    for (uint8_t f = 0; f < FIELD_COUNT; f++) {
      if (f != FIELD_MODE && cmd->has[f]) {
        *cmd = {};
        return "mode ne se combine avec aucun autre réglage";
      }
    }
  }
  return nullptr;
}

const char *check_new_password(const std::string &password, const std::string &default_password) {
  if (password.size() < PASSWORD_MIN || password.size() > TEXT_MAX)
    return "Le mot de passe doit faire de 8 à 64 caractères";
  if (!printable_ascii(password))
    return "Le mot de passe ne doit contenir ni accents ni caractères spéciaux invisibles";
  if (password == default_password)
    return "Choisis un autre mot de passe que celui par défaut";
  return nullptr;
}

const char *parse_mqtt(const std::string *broker, const std::string *port, const std::string *username,
                       const std::string *password, const std::string *prefix, const MqttValues &current,
                       MqttValues *out) {
  MqttValues v = current;
  if (broker == nullptr || !host_name(*broker))
    return "Broker : un nom d'hôte ou une adresse IP, 63 caractères au plus";
  v.broker = *broker;
  int p = 0;
  if (port == nullptr || !parse_value(*port, 1, 65535, &p))
    return "Port : un entier de 1 à 65535";
  v.port = static_cast<uint16_t>(p);
  if (username != nullptr) {
    if (username->size() > TEXT_MAX || !printable_ascii(*username))
      return "Utilisateur MQTT : 64 caractères au plus, sans accents";
    v.username = *username;
  }
  if (password != nullptr) {
    if (password->size() > TEXT_MAX || !printable_ascii(*password))
      return "Mot de passe MQTT : 64 caractères au plus, sans accents";
    v.password = *password;
  }
  if (prefix != nullptr) {
    if (!topic_prefix(*prefix))
      return "Préfixe : lettres, chiffres, - _ . et /, sans / au début, à la fin ni doublé, 64 caractères au plus";
    v.prefix = *prefix;
  }
  if (v.username.empty())
    v.password.clear();  // the client only sends a password with a user
  *out = v;
  return nullptr;
}

std::string mqtt_json(const MqttValues &v, bool custom, bool firmware) {
  std::string out = "{";
  append_string(out, "broker", v.broker);
  char buf[16];
  snprintf(buf, sizeof buf, ",\"port\":%u,", static_cast<unsigned>(v.port));
  out += buf;
  append_string(out, "username", v.username);
  out += ",\"password_set\":";
  out += v.password.empty() ? "false" : "true";
  out += ',';
  append_string(out, "prefix", v.prefix);
  out += ",\"custom\":";
  out += custom ? "true" : "false";
  out += ",\"firmware\":";
  out += firmware ? "true" : "false";
  out += '}';
  return out;
}

// Added 2026-12-29.
const char *check_wifi(const std::string *ssid, const std::string *password) {
  if (ssid == nullptr || ssid->empty() || ssid->size() > SSID_MAX)
    return "Réseau Wi-Fi : de 1 à 32 octets";
  for (unsigned char c : *ssid)
    if (c < 0x20 || c == 0x7F)
      return "Réseau Wi-Fi : pas de caractères invisibles";
  if (password == nullptr)
    return "Mot de passe Wi-Fi manquant";
  if (password->empty())
    return nullptr;  // an open network
  bool hex = password->size() == 64;
  for (char c : *password)
    hex = hex && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'));
  if (hex)
    return nullptr;
  if (password->size() < 8 || password->size() > 63 || !printable_ascii(*password))
    return "Mot de passe Wi-Fi : de 8 à 63 caractères sans accents, ou vide pour un réseau ouvert";
  return nullptr;
}

std::string wifi_json(const WifiInfo &w) {
  std::string out = "{";
  append_string(out, "name", w.name);
  out += ",\"connected\":";
  out += w.connected ? "true" : "false";
  out += ',';
  append_string(out, "ssid", w.ssid);
  out += ',';
  append_string(out, "ip", w.ip);
  out += '}';
  return out;
}

// Added 2026-12-29.
void Journal::add(uint32_t t, const std::string &fields, const std::string &merge) {
  if (this->count_ > 0 && !merge.empty()) {
    Entry &last = this->entries_[(this->count_ - 1) % SIZE];
    if (last.merge == merge && t - last.t <= MERGE_S) {
      last.t = t;
      last.fields = fields;
      this->version_++;
      return;
    }
  }
  Entry &e = this->entries_[this->count_ % SIZE];
  e.t = t;
  e.fields = fields;
  e.merge = merge;
  this->count_++;
  this->version_++;
}

std::string Journal::body() const {
  char buf[48];
  snprintf(buf, sizeof buf, "\"version\":%" PRIu32 ",\"entries\":[", this->version_);
  std::string out = buf;
  const uint32_t first = this->count_ > SIZE ? this->count_ - SIZE : 0;
  for (uint32_t i = first; i < this->count_; i++) {
    const Entry &e = this->entries_[i % SIZE];
    snprintf(buf, sizeof buf, "%s{\"t\":%" PRIu32 ",", i == first ? "" : ",", e.t);
    out += buf;
    out += e.fields;
    out += '}';
  }
  out += ']';
  return out;
}

std::string journal_json(uint32_t now, const std::string &body) {
  char buf[24];
  snprintf(buf, sizeof buf, "{\"now\":%" PRIu32 ",", now);
  return buf + body + "}";
}

namespace {
std::string kind(const char *k) {
  std::string out = "\"k\":\"";
  out += k;
  out += '"';
  return out;
}
void append_int(std::string &out, const char *key, int v) {
  char buf[40];
  snprintf(buf, sizeof buf, ",\"%s\":%d", key, v);
  out += buf;
}
void append_bool(std::string &out, const char *key, bool v) {
  out += ",\"";
  out += key;
  out += v ? "\":true" : "\":false";
}
}  // namespace

std::string entry_start(const char *reason) {
  std::string out = kind("start");
  out += ',';
  append_string(out, "reason", reason);
  return out;
}

static void append_outcome(std::string &out, const char *error) {
  append_bool(out, "ok", error == nullptr);
  if (error != nullptr) {
    out += ',';
    append_string(out, "error", error);
  }
}

std::string entry_command(const char *source, const Command &cmd, const char *error, const char *note) {
  std::string out = kind("cmd");
  out += ',';
  append_string(out, "src", source);
  for (uint8_t f = 0; f < FIELD_COUNT; f++)
    if (cmd.has[f])
      append_int(out, FIELD_NAMES[f], cmd.value[f]);
  append_outcome(out, error);
  if (error == nullptr && note != nullptr) {
    out += ',';
    append_string(out, "note", note);
  }
  return out;
}

std::string entry_held(int mode, bool applied) {
  std::string out = kind("held");
  append_int(out, "mode", mode);
  append_bool(out, "applied", applied);
  return out;
}

std::string entry_pair(const char *source, const char *error) {
  std::string out = kind("pair");
  out += ',';
  append_string(out, "src", source);
  append_outcome(out, error);
  return out;
}

std::string entry_zones(bool front, bool back, bool remote) {
  std::string out = kind("zones");
  append_int(out, "front", front);
  append_int(out, "back", back);
  append_bool(out, "remote", remote);
  return out;
}

std::string entry_level(uint8_t field, int value) {
  std::string out = kind("level");
  append_int(out, field < FIELD_COUNT ? FIELD_NAMES[field] : "value", value);
  return out;
}

std::string entry_auto(bool on) {
  std::string out = kind("auto");
  append_bool(out, "on", on);
  return out;
}

std::string entry_status(const std::string &status) {
  std::string out = kind("status");
  out += ',';
  append_string(out, "status", status);
  return out;
}

std::string entry_link(const char *link, bool up) {
  std::string out = kind(link);
  append_bool(out, "up", up);
  return out;
}

std::string entry_password() { return kind("password"); }

std::string state_json(const State &s) {
  char buf[160];
  std::string out;
  out.reserve(300);
  snprintf(buf, sizeof buf,
           "{\"front\":%d,\"back\":%d,\"brightness\":%d,\"temperature\":%d,\"auto\":%s,\"mode\":%d,\"radio\":%s,",
           s.front, s.back, s.brightness, s.temperature, s.auto_mode ? "true" : "false", s.mode,
           s.radio ? "true" : "false");
  out += buf;
  append_string(out, "status", s.status);
  out += ",\"mqtt\":";
  out += s.mqtt ? "true" : "false";
  out += ",\"rssi\":";
  if (s.has_rssi) {
    snprintf(buf, sizeof buf, "%d", s.rssi);
    out += buf;
  } else {
    out += "null";
  }
  out += ",\"address\":\"";
  if (s.address != 0) {
    snprintf(buf, sizeof buf, "%08" PRIX32, s.address);
    out += buf;
  }
  snprintf(buf, sizeof buf, "\",\"pairing\":%s,\"uptime\":%" PRIu32 ",", s.pairing ? "true" : "false", s.uptime);
  out += buf;
  append_string(out, "user", s.user);
  out += ",\"default_password\":";
  out += s.default_password ? "true" : "false";
  snprintf(buf, sizeof buf, ",\"journal\":%" PRIu32 "}", s.journal);
  out += buf;
  return out;
}

std::string result_json(const char *error) {
  if (error == nullptr)
    return "{\"ok\":true}";
  std::string out = "{\"ok\":false,";
  append_string(out, "error", error);
  out += '}';
  return out;
}

}  // namespace halo_web
}  // namespace esphome
