// Runtime settings stored in NVS and edited from the web GUI.
//
// Nothing in this file contains credentials. First boot starts a setup access
// point; the user enters WiFi and MQTT details in the browser, and those
// values are written to the ESP32 NVS partition.

#pragma once

#include <Arduino.h>

struct Settings {
  // Network
  String wifiSsid;
  String wifiPassword;
  String apPassword;   // password for the first-boot setup access point
  bool staticIp;
  String ip;
  String gateway;
  String subnet;
  String dns;

  // Identity
  String nodeId;
  String friendlyName;

  // Web GUI protection. Empty means no password is required on the LAN.
  String adminPassword;

  // MQTT
  bool mqttEnabled;
  String mqttHost;
  uint16_t mqttPort;
  String mqttUser;
  String mqttPassword;
  String mqttBaseTopic;
  bool mqttDiscovery;
  String mqttDiscoveryPrefix;

  // Modbus
  uint16_t modbusPort;
  uint8_t modbusUnitId;

  // Radio behaviour
  uint32_t pollIntervalMs;
  uint32_t responseTimeoutMs;

  // OTA. Empty disables OTA rather than exposing an unauthenticated port.
  String otaPassword;

  void load();
  bool save() const;
  static void factoryReset();

  bool hasWifi() const { return !wifiSsid.isEmpty(); }
  bool hasMqtt() const { return mqttEnabled && !mqttHost.isEmpty(); }

  String apSsid() const;
  String mdnsName() const;

  static String chipSuffix();
};

// Helpers shared by the settings page and the JSON API.
bool parsePort(const String& text, uint16_t& value);
bool parseUint32(const String& text, uint32_t minValue, uint32_t maxValue,
                 uint32_t& value);
bool parseIpv4(const String& text);
String sanitizeNodeId(const String& text);
