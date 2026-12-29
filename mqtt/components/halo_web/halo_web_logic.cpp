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

const char *const FIELD_NAMES[FIELD_COUNT] = {"front", "back", "brightness", "temperature", "auto"};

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
    return "Aucun réglage reconnu : front, back, brightness, temperature ou auto";
  if (cmd->has[FIELD_AUTO] && (cmd->has[FIELD_BRIGHTNESS] || cmd->has[FIELD_TEMPERATURE])) {
    *cmd = {};
    return "auto ne se combine ni avec brightness ni avec temperature";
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

std::string state_json(const State &s) {
  char buf[160];
  std::string out;
  out.reserve(300);
  snprintf(buf, sizeof buf, "{\"front\":%d,\"back\":%d,\"brightness\":%d,\"temperature\":%d,\"auto\":%s,\"radio\":%s,",
           s.front, s.back, s.brightness, s.temperature, s.auto_mode ? "true" : "false", s.radio ? "true" : "false");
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
  out += '}';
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
