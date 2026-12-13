#include "settings.h"

#include <Preferences.h>

#include <ctype.h>
#include <stdlib.h>

namespace {

constexpr const char* kNamespace = "heru";

constexpr uint16_t kDefaultMqttPort = 1883;
constexpr uint16_t kDefaultModbusPort = 502;
constexpr uint32_t kDefaultPollMs = 1000;
constexpr uint32_t kDefaultResponseTimeoutMs = 120;
constexpr const char* kDefaultBaseTopic = "heru";
constexpr const char* kDefaultDiscoveryPrefix = "homeassistant";
// The first-boot setup access point is open. There is no default password in
// the source; the user sets an AP password and an admin password in the GUI.
constexpr const char* kDefaultApPassword = "";

String readString(Preferences& prefs, const char* key, const char* fallback) {
  return prefs.getString(key, fallback);
}

}  // namespace

String Settings::chipSuffix() {
  const uint16_t suffix = static_cast<uint16_t>(ESP.getEfuseMac() & 0xFFFF);
  char buffer[5];
  snprintf(buffer, sizeof(buffer), "%04x", suffix);
  return String(buffer);
}

String Settings::apSsid() const {
  String suffix = chipSuffix();
  suffix.toUpperCase();
  return "HERU-FTX-" + suffix;
}

String Settings::mdnsName() const {
  return "heru-ftx-" + chipSuffix();
}

void Settings::load() {
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) {
    // No namespace yet: use factory defaults and let the setup portal run.
    nodeId = "heru_" + chipSuffix();
    friendlyName = "HERU FTX";
    apPassword = kDefaultApPassword;
    staticIp = false;
    ip = "";
    gateway = "";
    subnet = "255.255.255.0";
    dns = "";
    adminPassword = "";
    mqttEnabled = false;
    mqttHost = "";
    mqttPort = kDefaultMqttPort;
    mqttUser = "";
    mqttPassword = "";
    mqttBaseTopic = kDefaultBaseTopic;
    mqttDiscovery = true;
    mqttDiscoveryPrefix = kDefaultDiscoveryPrefix;
    modbusPort = kDefaultModbusPort;
    modbusUnitId = 1;
    pollIntervalMs = kDefaultPollMs;
    responseTimeoutMs = kDefaultResponseTimeoutMs;
    otaPassword = "";
    return;
  }

  const String defaultNodeId = "heru_" + chipSuffix();
  nodeId = readString(prefs, "node_id", defaultNodeId.c_str());
  friendlyName = readString(prefs, "friendly", "HERU FTX");

  wifiSsid = readString(prefs, "wifi_ssid", "");
  wifiPassword = readString(prefs, "wifi_pass", "");
  apPassword = readString(prefs, "ap_pass", kDefaultApPassword);
  if (!apPassword.isEmpty() &&
      (apPassword.length() < 8 || apPassword.length() > 63)) {
    apPassword = kDefaultApPassword;
  }
  staticIp = prefs.getBool("static_ip", false);
  ip = readString(prefs, "ip", "");
  gateway = readString(prefs, "gw", "");
  subnet = readString(prefs, "subnet", "255.255.255.0");
  dns = readString(prefs, "dns", "");

  adminPassword = readString(prefs, "admin_pass", "");

  mqttEnabled = prefs.getBool("mqtt_en", false);
  mqttHost = readString(prefs, "mqtt_host", "");
  mqttPort = prefs.getUShort("mqtt_port", kDefaultMqttPort);
  mqttUser = readString(prefs, "mqtt_user", "");
  mqttPassword = readString(prefs, "mqtt_pass", "");
  mqttBaseTopic = readString(prefs, "mqtt_base", kDefaultBaseTopic);
  mqttDiscovery = prefs.getBool("mqtt_disc", true);
  mqttDiscoveryPrefix =
      readString(prefs, "disc_prefix", kDefaultDiscoveryPrefix);

  modbusPort = prefs.getUShort("mb_port", kDefaultModbusPort);
  modbusUnitId = static_cast<uint8_t>(prefs.getUShort("mb_unit", 1));
  pollIntervalMs = prefs.getULong("poll_ms", kDefaultPollMs);
  responseTimeoutMs = prefs.getULong("resp_ms", kDefaultResponseTimeoutMs);

  otaPassword = readString(prefs, "ota_pass", "");
  prefs.end();

  // Repair values that could have been written by an older firmware or a
  // partially completed save.
  nodeId = sanitizeNodeId(nodeId);
  if (nodeId.isEmpty()) {
    nodeId = "heru_" + chipSuffix();
  }
  if (friendlyName.isEmpty()) {
    friendlyName = "HERU FTX";
  }
  if (mqttBaseTopic.isEmpty()) {
    mqttBaseTopic = kDefaultBaseTopic;
  }
  if (mqttDiscoveryPrefix.isEmpty()) {
    mqttDiscoveryPrefix = kDefaultDiscoveryPrefix;
  }
  if (mqttPort == 0) {
    mqttPort = kDefaultMqttPort;
  }
  if (modbusPort == 0 || modbusPort == 80) {
    modbusPort = kDefaultModbusPort;
  }
  if (modbusUnitId == 0) {
    modbusUnitId = 1;
  }
  if (pollIntervalMs < 250) {
    pollIntervalMs = kDefaultPollMs;
  }
  if (responseTimeoutMs < 20) {
    responseTimeoutMs = kDefaultResponseTimeoutMs;
  }
}

bool Settings::save() const {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) {
    return false;
  }
  prefs.putString("node_id", nodeId);
  prefs.putString("friendly", friendlyName);

  prefs.putString("wifi_ssid", wifiSsid);
  prefs.putString("wifi_pass", wifiPassword);
  prefs.putString("ap_pass", apPassword);
  prefs.putBool("static_ip", staticIp);
  prefs.putString("ip", ip);
  prefs.putString("gw", gateway);
  prefs.putString("subnet", subnet);
  prefs.putString("dns", dns);

  prefs.putString("admin_pass", adminPassword);

  prefs.putBool("mqtt_en", mqttEnabled);
  prefs.putString("mqtt_host", mqttHost);
  prefs.putUShort("mqtt_port", mqttPort);
  prefs.putString("mqtt_user", mqttUser);
  prefs.putString("mqtt_pass", mqttPassword);
  prefs.putString("mqtt_base", mqttBaseTopic);
  prefs.putBool("mqtt_disc", mqttDiscovery);
  prefs.putString("disc_prefix", mqttDiscoveryPrefix);

  prefs.putUShort("mb_port", modbusPort);
  prefs.putUShort("mb_unit", modbusUnitId);
  prefs.putULong("poll_ms", pollIntervalMs);
  prefs.putULong("resp_ms", responseTimeoutMs);

  prefs.putString("ota_pass", otaPassword);
  prefs.end();
  return true;
}

void Settings::factoryReset() {
  Preferences prefs;
  if (prefs.begin(kNamespace, false)) {
    prefs.clear();
    prefs.end();
  }
}

bool parsePort(const String& text, uint16_t& value) {
  if (text.isEmpty() || text.length() > 5) {
    return false;
  }
  for (size_t i = 0; i < text.length(); ++i) {
    if (!isDigit(text[i])) {
      return false;
    }
  }
  const long parsed = text.toInt();
  if (parsed < 1 || parsed > 65535) {
    return false;
  }
  value = static_cast<uint16_t>(parsed);
  return true;
}

bool parseUint32(const String& text, uint32_t minValue, uint32_t maxValue,
                 uint32_t& value) {
  if (text.isEmpty() || text.length() > 10) {
    return false;
  }
  for (size_t i = 0; i < text.length(); ++i) {
    if (!isDigit(text[i])) {
      return false;
    }
  }
  const uint64_t parsed = strtoull(text.c_str(), nullptr, 10);
  if (parsed < minValue || parsed > maxValue) {
    return false;
  }
  value = static_cast<uint32_t>(parsed);
  return true;
}

bool parseIpv4(const String& text) {
  int parts[4] = {0, 0, 0, 0};
  int index = 0;
  int value = 0;
  bool hasDigit = false;
  for (size_t i = 0; i < text.length(); ++i) {
    const char c = text[i];
    if (c == '.') {
      if (!hasDigit || index >= 3) {
        return false;
      }
      parts[index++] = value;
      value = 0;
      hasDigit = false;
    } else if (isDigit(c)) {
      value = value * 10 + (c - '0');
      if (value > 255) {
        return false;
      }
      hasDigit = true;
    } else {
      return false;
    }
  }
  if (!hasDigit || index != 3) {
    return false;
  }
  parts[3] = value;
  return true;
}

String sanitizeNodeId(const String& text) {
  String out;
  out.reserve(text.length());
  for (size_t i = 0; i < text.length(); ++i) {
    const char c = static_cast<char>(tolower(text[i]));
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') {
      out += c;
    } else if (c == '-' || c == ' ') {
      out += '_';
    }
  }
  return out;
}
