// HERU FTX radio bridge for ESP32.
//
// The firmware impersonates the original nRF905 remote for the six captured
// command frames, mirrors the unit's responses into Modbus TCP, MQTT and a
// small web dashboard, and listens for the physical remote while idle.
//
// See docs/ for wiring, protocol, Modbus and Home Assistant notes.

#include <Arduino.h>
#include <ArduinoOTA.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <PubSubClient.h>
#include <SPI.h>
#include <WebServer.h>
#include <WiFi.h>

#include <ctype.h>
#include <string.h>

#include "board.h"
#include "heru_protocol.h"
#include "heru_version.h"
#include "modbus_tcp.h"
#include "nrf905.h"
#include "settings.h"
#include "web_ui.h"

namespace {

// ---------------------------------------------------------------------------
// Globals
// ---------------------------------------------------------------------------

Settings settings;

WebServer webServer(80);
DNSServer dnsServer;
WiFiServer modbusServer;
WiFiClient modbusClient;
WiFiClient mqttTransport;
PubSubClient mqtt(mqttTransport);

const Nrf905::Pins kRadioPins = {
    PIN_NRF905_CSN, PIN_NRF905_CE,   PIN_NRF905_TXEN, PIN_NRF905_PWR,
    PIN_NRF905_DR,  PIN_NRF905_SCK,  PIN_NRF905_MISO, PIN_NRF905_MOSI};
const Nrf905::Config kRadioConfig = {NRF905_CONFIG_REGISTERS};
Nrf905 radio(SPI, kRadioPins, kRadioConfig, NRF905_SPI_HZ);

constexpr char kDegreesC[] = "\xC2\xB0" "C";
constexpr uint32_t kMqttPublishIntervalMs = 5000;
constexpr uint32_t kMqttRetryIntervalMs = 5000;
constexpr uint32_t kModbusIdleTimeoutMs = 60000;

struct State {
  bool temperaturesValid = false;
  heru::Temperatures temperatures{};
  bool statusValid = false;
  heru::Status status{};
  uint32_t lastFrameMs = 0;
  uint32_t validFrames = 0;
  uint32_t badFrames = 0;
  uint32_t timeouts = 0;
  uint32_t polls = 0;
  uint32_t commandsSent = 0;
  uint32_t unknownFrames = 0;
};

State state;

bool apActive = false;
bool mdnsStarted = false;
bool otaActive = false;
bool factoryResetPending = false;

uint32_t bootMs = 0;
uint32_t lastWifiAttemptMs = 0;
uint32_t restartAt = 0;
uint32_t lastMqttAttemptMs = 0;
uint32_t lastMqttPublishMs = 0;
uint32_t factoryButtonPressedAt = 0;

char csrfTokenText[9] = {0};

// Radio poll state machine.
enum class Phase : uint8_t { Idle, AwaitTemperatures, AwaitStatus };
Phase phase = Phase::Idle;
uint32_t phaseDeadlineMs = 0;
uint32_t nextPollMs = 0;
uint8_t retryCount = 0;
bool commandPending = false;
heru::Command pendingCommand = heru::Command::AwayOn;

// Modbus stream buffer.
uint8_t modbusRequestBuffer[modbus::kMaxAduLength];
uint8_t modbusResponseBuffer[modbus::kMaxAduLength];
size_t modbusRequestLength = 0;
uint32_t lastModbusActivityMs = 0;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

bool boolJson(bool value) { return value ? "true" : "false"; }

String htmlEscape(const String& input) {
  String out;
  out.reserve(input.length() + 8);
  for (size_t i = 0; i < input.length(); ++i) {
    switch (input[i]) {
      case '&':
        out += "&amp;";
        break;
      case '<':
        out += "&lt;";
        break;
      case '>':
        out += "&gt;";
        break;
      case '"':
        out += "&quot;";
        break;
      case '\'':
        out += "&#39;";
        break;
      default:
        out += input[i];
        break;
    }
  }
  return out;
}

String jsonEscape(const String& input) {
  String out;
  out.reserve(input.length() + 8);
  for (size_t i = 0; i < input.length(); ++i) {
    const char c = input[i];
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (static_cast<unsigned char>(c) >= 0x20) {
          out += c;
        }
        break;
    }
  }
  return out;
}

const char* checked(bool value) { return value ? " checked" : ""; }

String stateTopic(const String& leaf) {
  return settings.mqttBaseTopic + "/" + settings.nodeId + "/" + leaf;
}

String availabilityTopic() { return stateTopic("availability"); }

bool validTopicToken(const String& text) {
  if (text.isEmpty() || text.length() > 32 || text[0] == '/' ||
      text[text.length() - 1] == '/') {
    return false;
  }
  for (size_t i = 0; i < text.length(); ++i) {
    const char c = text[i];
    if (!(isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' ||
          c == '/')) {
      return false;
    }
  }
  return text.indexOf("//") < 0;
}

bool parseOnOff(const String& input, bool& on) {
  String value = input;
  value.trim();
  value.toLowerCase();
  if (value == "1" || value == "on" || value == "true") {
    on = true;
    return true;
  }
  if (value == "0" || value == "off" || value == "false") {
    on = false;
    return true;
  }
  return false;
}

int32_t lastFrameAgeSeconds(uint32_t now) {
  if (state.lastFrameMs == 0) {
    return -1;
  }
  return static_cast<int32_t>((now - state.lastFrameMs) / 1000);
}

String renderMessage(const String& title, const String& body) {
  String page = kMessageHtml;
  page.replace("{{TITLE}}", htmlEscape(title));
  page.replace("{{BODY}}", htmlEscape(body));
  return page;
}

void sendHtml(int code, const String& html) {
  webServer.sendHeader("Cache-Control", "no-store");
  webServer.send(code, "text/html; charset=utf-8", html);
}

void sendJson(int code, const String& json) {
  webServer.sendHeader("Cache-Control", "no-store");
  webServer.send(code, "application/json; charset=utf-8", json);
}

// ---------------------------------------------------------------------------
// Modbus register map
// ---------------------------------------------------------------------------

void queueCommand(heru::Command command);
void publishState(bool force);

class HeruRegisters : public modbus::RegisterMap {
 public:
  uint16_t holdingCount() const override { return 32; }

  uint16_t readHolding(uint16_t address) const override {
    switch (address) {
      case 0:
        return static_cast<uint16_t>(state.temperatures.outdoor_air_dc);
      case 1:
        return static_cast<uint16_t>(state.temperatures.exhaust_air_dc);
      case 2:
        return static_cast<uint16_t>(state.temperatures.supply_air_dc);
      case 3:
        return static_cast<uint16_t>(state.temperatures.extract_air_dc);
      case 4:
        return state.status.supply_fan_rpm;
      case 5:
        return state.status.extract_fan_rpm;
      case 6:
        return state.status.away ? 1 : 0;
      case 7:
        return state.status.force ? 1 : 0;
      case 20:
        return static_cast<uint16_t>(millis() / 1000);
      case 21:
        return static_cast<uint16_t>(static_cast<int16_t>(WiFi.RSSI()));
      case 22:
        return static_cast<uint16_t>(state.validFrames);
      case 23:
        return static_cast<uint16_t>(state.timeouts);
      case 24: {
        const int32_t age = lastFrameAgeSeconds(millis());
        return age < 0 ? 0xFFFF : static_cast<uint16_t>(age);
      }
      default:
        return 0;
    }
  }

  bool isHoldingWritable(uint16_t address) const override {
    return address == 10 || address == 11;
  }

  bool writeHolding(uint16_t address, uint16_t value) override {
    if (address == 10) {
      const bool on = value != 0;
      state.status.away = on;
      queueCommand(on ? heru::Command::AwayOn : heru::Command::AwayOff);
      publishState(true);
      return true;
    }
    if (address == 11) {
      const bool on = value != 0;
      state.status.force = on;
      queueCommand(on ? heru::Command::ForceOn : heru::Command::ForceOff);
      publishState(true);
      return true;
    }
    return false;
  }
};

HeruRegisters registers;

// ---------------------------------------------------------------------------
// Radio engine
// ---------------------------------------------------------------------------

void publishRawFrame(const uint8_t* frame, size_t length) {
  if (!mqtt.connected()) {
    return;
  }
  char hex[3 * heru::kMaxFrameLength + 1] = {0};
  size_t cursor = 0;
  for (size_t i = 0; i < length && cursor + 3 < sizeof(hex); ++i) {
    snprintf(hex + cursor, sizeof(hex) - cursor, "%02X", frame[i]);
    cursor += 2;
  }
  mqtt.publish(stateTopic("raw").c_str(), hex, false);
}

void logFrame(const char* label, const uint8_t* frame, size_t length,
              uint16_t command) {
  Serial.printf("%s cmd=0x%04X len=%u:", label, command,
                static_cast<unsigned>(length));
  for (size_t i = 0; i < length; ++i) {
    Serial.printf(" %02X", frame[i]);
  }
  Serial.println();
}

void sendRequest(heru::Command command) {
  const uint8_t* bytes = heru::commandBytes(command);
  const size_t size = heru::commandSize(command);
  if (radio.send(bytes, size)) {
    if (command == heru::Command::PollStatusA) {
      ++state.polls;
    }
    Serial.printf("TX %s\n", heru::commandName(command));
  } else {
    Serial.println("Radio transmit failed");
  }
}

void queueCommand(heru::Command command) {
  pendingCommand = command;
  commandPending = true;
}

void handleFrame(const uint8_t* buffer, size_t length) {
  const size_t total = heru::frameSize(buffer, length);
  if (total == 0) {
    ++state.badFrames;
    return;
  }
  uint16_t command = 0;
  if (!heru::frameCommand(buffer, total, command)) {
    ++state.badFrames;
    return;
  }

  ++state.validFrames;
  state.lastFrameMs = millis();

  heru::Temperatures temperatures{};
  if (heru::decodeTemperatures(buffer, length, temperatures)) {
    state.temperatures = temperatures;
    state.temperaturesValid = true;
    if (phase == Phase::AwaitTemperatures) {
      sendRequest(heru::Command::PollStatusB);
      phase = Phase::AwaitStatus;
      phaseDeadlineMs = millis() + settings.responseTimeoutMs;
      retryCount = 0;
    }
    return;
  }

  heru::Status status{};
  if (heru::decodeStatus(buffer, length, status)) {
    state.status = status;
    state.statusValid = true;
    if (phase == Phase::AwaitStatus) {
      phase = Phase::Idle;
      nextPollMs = millis() + settings.pollIntervalMs;
    }
    return;
  }

  // A physical remote press heard while the bridge is listening. The away and
  // boost frames carry one payload byte at offset 10 (see docs/protocol.md).
  if (total > heru::kOffsetPayload &&
      (command == heru::kCmdAwayOn || command == heru::kCmdForceOn)) {
    const bool on = buffer[heru::kOffsetPayload] != 0;
    if (command == heru::kCmdAwayOn) {
      state.status.away = on;
    } else {
      state.status.force = on;
    }
    Serial.printf("Remote %s %s\n",
                  command == heru::kCmdAwayOn ? "away" : "boost",
                  on ? "on" : "off");
    publishState(true);
    return;
  }

  // Another controller's poll is harmless; anything else is a new command
  // that the user can capture and add as a replayed frame.
  if (command == heru::kCmdRequestStatusA ||
      command == heru::kCmdRequestStatusB) {
    return;
  }

  ++state.unknownFrames;
  logFrame("Unknown frame", buffer, total, command);
  Serial.printf("  dst=%02X%02X%02X%02X src=%02X%02X%02X\n",
                buffer[1], buffer[2], buffer[3], buffer[4], buffer[5],
                buffer[6], buffer[7]);
  publishRawFrame(buffer, total);
}

void serviceRadio(uint32_t now) {
  uint8_t buffer[heru::kMaxFrameLength];
  for (int i = 0; i < 2; ++i) {
    const size_t received = radio.receive(buffer, sizeof(buffer));
    if (received == 0) {
      break;
    }
    handleFrame(buffer, received);
  }

  switch (phase) {
    case Phase::Idle:
      if (commandPending) {
        commandPending = false;
        const uint8_t* bytes = heru::commandBytes(pendingCommand);
        const size_t size = heru::commandSize(pendingCommand);
        if (radio.send(bytes, size)) {
          ++state.commandsSent;
          Serial.printf("TX %s\n", heru::commandName(pendingCommand));
        } else {
          Serial.println("Radio transmit failed");
        }
        nextPollMs = now + 150;
        break;
      }
      if (static_cast<int32_t>(now - nextPollMs) >= 0) {
        sendRequest(heru::Command::PollStatusA);
        phase = Phase::AwaitTemperatures;
        phaseDeadlineMs = now + settings.responseTimeoutMs;
        retryCount = 0;
      }
      break;

    case Phase::AwaitTemperatures:
      if (static_cast<int32_t>(now - phaseDeadlineMs) >= 0) {
        ++state.timeouts;
        if (retryCount == 0) {
          retryCount = 1;
          sendRequest(heru::Command::PollStatusA);
          phaseDeadlineMs = now + settings.responseTimeoutMs;
        } else {
          retryCount = 0;
          sendRequest(heru::Command::PollStatusB);
          phase = Phase::AwaitStatus;
          phaseDeadlineMs = now + settings.responseTimeoutMs;
        }
      }
      break;

    case Phase::AwaitStatus:
      if (static_cast<int32_t>(now - phaseDeadlineMs) >= 0) {
        ++state.timeouts;
        if (retryCount == 0) {
          retryCount = 1;
          sendRequest(heru::Command::PollStatusB);
          phaseDeadlineMs = now + settings.responseTimeoutMs;
        } else {
          retryCount = 0;
          phase = Phase::Idle;
          nextPollMs = now + settings.pollIntervalMs;
        }
      }
      break;
  }
}

// ---------------------------------------------------------------------------
// MQTT and Home Assistant discovery
// ---------------------------------------------------------------------------

String deviceJson() {
  return String("\"device\":{\"identifiers\":[\"") + settings.nodeId +
         "\"],\"name\":\"" + jsonEscape(settings.friendlyName) +
         "\",\"manufacturer\":\"HERU\",\"model\":\"FTX nRF905 bridge\","
         "\"sw_version\":\"" HERU_FIRMWARE_VERSION "\"}";
}

String originJson() {
  return String("\"o\":{\"name\":\"HERU FTX bridge\",\"sw\":\"") +
         HERU_FIRMWARE_VERSION + "\"}";
}

void publishSensorDiscovery(const char* objectId, const char* name,
                            const String& topic, const char* unit,
                            const char* deviceClass, const char* stateClass,
                            const char* entityCategory) {
  if (!settings.mqttDiscovery) {
    return;
  }
  const String configTopic = settings.mqttDiscoveryPrefix + "/sensor/" +
                             settings.nodeId + "/" + objectId + "/config";
  String payload = "{\"name\":\"" + jsonEscape(String(name)) +
                   "\",\"unique_id\":\"" + settings.nodeId + "_" + objectId +
                   "\",\"state_topic\":\"" + topic + "\"";
  if (unit != nullptr && unit[0] != '\0') {
    payload += ",\"unit_of_measurement\":\"" + String(unit) + "\"";
  }
  if (deviceClass != nullptr && deviceClass[0] != '\0') {
    payload += ",\"device_class\":\"" + String(deviceClass) + "\"";
  }
  if (stateClass != nullptr && stateClass[0] != '\0') {
    payload += ",\"state_class\":\"" + String(stateClass) + "\"";
  }
  if (entityCategory != nullptr && entityCategory[0] != '\0') {
    payload += ",\"entity_category\":\"" + String(entityCategory) + "\"";
  }
  payload += ",\"availability_topic\":\"" + availabilityTopic() +
             "\",\"payload_available\":\"online\","
             "\"payload_not_available\":\"offline\"," +
             deviceJson() + "," + originJson() + "}";
  mqtt.publish(configTopic.c_str(), payload.c_str(), true);
}

void publishSwitchDiscovery(const char* objectId, const char* name,
                            const String& commandTopic,
                            const String& statusTopic) {
  if (!settings.mqttDiscovery) {
    return;
  }
  const String configTopic = settings.mqttDiscoveryPrefix + "/switch/" +
                             settings.nodeId + "/" + objectId + "/config";
  String payload = "{\"name\":\"" + jsonEscape(String(name)) +
                   "\",\"unique_id\":\"" + settings.nodeId + "_" + objectId +
                   "\",\"command_topic\":\"" + commandTopic +
                   "\",\"state_topic\":\"" + statusTopic +
                   "\",\"payload_on\":\"1\",\"payload_off\":\"0\","
                   "\"state_on\":\"1\",\"state_off\":\"0\","
                   "\"availability_topic\":\"" +
                   availabilityTopic() +
                   "\",\"payload_available\":\"online\","
                   "\"payload_not_available\":\"offline\"," +
                   deviceJson() + "," + originJson() + "}";
  mqtt.publish(configTopic.c_str(), payload.c_str(), true);
}

void publishDiscovery() {
  if (!settings.mqttDiscovery) {
    return;
  }
  publishSensorDiscovery("outdoor_air", "Outdoor air",
                         stateTopic("temperature/outdoor_air"), kDegreesC,
                         "temperature", "measurement", nullptr);
  publishSensorDiscovery("extract_air", "Extract air",
                         stateTopic("temperature/extract_air"), kDegreesC,
                         "temperature", "measurement", nullptr);
  publishSensorDiscovery("supply_air", "Supply air",
                         stateTopic("temperature/supply_air"), kDegreesC,
                         "temperature", "measurement", nullptr);
  publishSensorDiscovery("exhaust_air", "Exhaust air",
                         stateTopic("temperature/exhaust_air"), kDegreesC,
                         "temperature", "measurement", nullptr);
  publishSensorDiscovery("supply_fan", "Supply fan", stateTopic("fan/supply"),
                         "rpm", nullptr, "measurement", nullptr);
  publishSensorDiscovery("extract_fan", "Extract fan",
                         stateTopic("fan/extract"), "rpm", nullptr,
                         "measurement", nullptr);
  publishSensorDiscovery("wifi_rssi", "WiFi signal",
                         stateTopic("diagnostic/rssi"), "dBm",
                         "signal_strength", "measurement", "diagnostic");
  publishSensorDiscovery("uptime", "Uptime", stateTopic("diagnostic/uptime"),
                         "s", "duration", "total_increasing", "diagnostic");
  publishSensorDiscovery("radio_timeouts", "Radio timeouts",
                         stateTopic("diagnostic/timeouts"), nullptr, nullptr,
                         "total_increasing", "diagnostic");
  publishSwitchDiscovery("away", "Away mode", stateTopic("away/set"),
                         stateTopic("away"));
  publishSwitchDiscovery("boost", "Boost", stateTopic("boost/set"),
                         stateTopic("boost"));
}

void publishFloat(const String& topic, bool valid, float value) {
  char buffer[16];
  if (!valid) {
    snprintf(buffer, sizeof(buffer), "unknown");
  } else {
    snprintf(buffer, sizeof(buffer), "%.1f", value);
  }
  mqtt.publish(topic.c_str(), buffer, true);
}

void publishUint(const String& topic, bool valid, uint32_t value) {
  char buffer[16];
  if (!valid) {
    snprintf(buffer, sizeof(buffer), "unknown");
  } else {
    snprintf(buffer, sizeof(buffer), "%lu", static_cast<unsigned long>(value));
  }
  mqtt.publish(topic.c_str(), buffer, true);
}

void publishState(bool force) {
  if (!mqtt.connected()) {
    return;
  }
  const uint32_t now = millis();
  if (!force && now - lastMqttPublishMs < kMqttPublishIntervalMs) {
    return;
  }
  lastMqttPublishMs = now;

  const bool tempsValid = state.temperaturesValid;
  publishFloat(stateTopic("temperature/outdoor_air"), tempsValid,
               state.temperatures.outdoor_air_dc / 10.0f);
  publishFloat(stateTopic("temperature/extract_air"), tempsValid,
               state.temperatures.extract_air_dc / 10.0f);
  publishFloat(stateTopic("temperature/supply_air"), tempsValid,
               state.temperatures.supply_air_dc / 10.0f);
  publishFloat(stateTopic("temperature/exhaust_air"), tempsValid,
               state.temperatures.exhaust_air_dc / 10.0f);
  publishUint(stateTopic("fan/supply"), state.statusValid,
              state.status.supply_fan_rpm);
  publishUint(stateTopic("fan/extract"), state.statusValid,
              state.status.extract_fan_rpm);
  mqtt.publish(stateTopic("away").c_str(), state.status.away ? "1" : "0", true);
  mqtt.publish(stateTopic("boost").c_str(), state.status.force ? "1" : "0",
               true);
  mqtt.publish(stateTopic("diagnostic/rssi").c_str(),
               String(WiFi.RSSI()).c_str(), true);
  mqtt.publish(stateTopic("diagnostic/uptime").c_str(),
               String(now / 1000).c_str(), true);
  mqtt.publish(stateTopic("diagnostic/timeouts").c_str(),
               String(state.timeouts).c_str(), true);
}

void mqttCallback(char* topic, uint8_t* payload, unsigned int length) {
  String value;
  value.reserve(length);
  for (unsigned int i = 0; i < length; ++i) {
    value += static_cast<char>(payload[i]);
  }
  bool on = false;
  if (!parseOnOff(value, on)) {
    Serial.printf("MQTT command with invalid payload on %s\n", topic);
    return;
  }

  const String awaySet = stateTopic("away/set");
  const String boostSet = stateTopic("boost/set");
  if (String(topic) == awaySet) {
    state.status.away = on;
    queueCommand(on ? heru::Command::AwayOn : heru::Command::AwayOff);
  } else if (String(topic) == boostSet) {
    state.status.force = on;
    queueCommand(on ? heru::Command::ForceOn : heru::Command::ForceOff);
  } else {
    return;
  }
  publishState(true);
}

void serviceMqtt(uint32_t now) {
  if (!settings.hasMqtt() || WiFi.status() != WL_CONNECTED) {
    return;
  }
  if (!mqtt.connected()) {
    if (now - lastMqttAttemptMs < kMqttRetryIntervalMs) {
      return;
    }
    lastMqttAttemptMs = now;
    const String clientId = settings.nodeId + "-" + Settings::chipSuffix();
    const bool connected =
        settings.mqttUser.isEmpty()
            ? mqtt.connect(clientId.c_str(), nullptr, nullptr,
                           availabilityTopic().c_str(), 0, true, "offline")
            : mqtt.connect(clientId.c_str(), settings.mqttUser.c_str(),
                           settings.mqttPassword.c_str(),
                           availabilityTopic().c_str(), 0, true, "offline");
    if (!connected) {
      Serial.printf("MQTT connection failed, state %d\n", mqtt.state());
      return;
    }
    Serial.println("MQTT connected");
    mqtt.publish(availabilityTopic().c_str(), "online", true);
    mqtt.subscribe(stateTopic("away/set").c_str());
    mqtt.subscribe(stateTopic("boost/set").c_str());
    publishDiscovery();
    publishState(true);
    return;
  }
  mqtt.loop();
  publishState(false);
}

// ---------------------------------------------------------------------------
// WiFi, mDNS and OTA
// ---------------------------------------------------------------------------

String apBannerHtml() {
  if (!apActive) {
    return "";
  }
  const String ip = WiFi.softAPIP().toString();
  return "<div class=\"banner\">Setup mode: connect to <strong>" +
         htmlEscape(settings.apSsid()) +
         "</strong> and open <a href=\"http://" + ip + "/\">http://" + ip +
         "/</a>. Open Settings to enter your WiFi details.</div>";
}

void startMdns() {
  if (mdnsStarted || WiFi.status() != WL_CONNECTED) {
    return;
  }
  if (MDNS.begin(settings.mdnsName().c_str())) {
    MDNS.addService("http", "tcp", 80);
    mdnsStarted = true;
    Serial.printf("mDNS: http://%s.local/\n", settings.mdnsName().c_str());
  }
}

void startAccessPoint() {
  if (apActive) {
    return;
  }
  WiFi.mode(WIFI_AP_STA);
  const bool open = settings.apPassword.isEmpty();
  WiFi.softAP(settings.apSsid().c_str(),
              open ? nullptr : settings.apPassword.c_str());
  delay(50);
  dnsServer.start(53, "*", WiFi.softAPIP());
  apActive = true;
  Serial.printf("Setup AP: %s  http://%s/\n", settings.apSsid().c_str(),
                WiFi.softAPIP().toString().c_str());
}

void stopAccessPoint() {
  if (!apActive) {
    return;
  }
  dnsServer.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apActive = false;
  Serial.println("Setup AP stopped");
}

bool connectWifi(uint32_t timeoutMs) {
  if (!settings.hasWifi()) {
    return false;
  }
  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setHostname(settings.mdnsName().c_str());
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);

  if (settings.staticIp) {
    IPAddress ip;
    IPAddress gateway;
    IPAddress subnet;
    IPAddress dns;
    if (ip.fromString(settings.ip) && gateway.fromString(settings.gateway) &&
        subnet.fromString(settings.subnet) && dns.fromString(settings.dns)) {
      WiFi.config(ip, gateway, subnet, dns);
    }
  }

  WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPassword.c_str());
  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
    delay(250);
    Serial.print('.');
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("WiFi connected: %s (%s)\n", settings.wifiSsid.c_str(),
                  WiFi.localIP().toString().c_str());
    return true;
  }
  Serial.println("WiFi connection timed out");
  return false;
}

void serviceWifi(uint32_t now) {
  if (WiFi.status() == WL_CONNECTED) {
    startMdns();
    if (apActive) {
      stopAccessPoint();
    }
    return;
  }
  if (!settings.hasWifi()) {
    return;
  }
  if (now - lastWifiAttemptMs >= 15000) {
    lastWifiAttemptMs = now;
    Serial.println("Retrying WiFi");
    WiFi.reconnect();
  }
  if (!apActive && now - bootMs >= 30000) {
    startAccessPoint();
  }
}

void setupOta() {
  if (settings.otaPassword.length() < 8) {
    Serial.println("OTA disabled (no OTA password)");
    return;
  }
  ArduinoOTA.setHostname(settings.mdnsName().c_str());
  ArduinoOTA.setPassword(settings.otaPassword.c_str());
  ArduinoOTA.begin();
  otaActive = true;
  Serial.println("OTA enabled");
}

// ---------------------------------------------------------------------------
// Web handlers
// ---------------------------------------------------------------------------

bool checkAuth() {
  if (settings.adminPassword.isEmpty()) {
    return true;
  }
  if (webServer.authenticate("admin", settings.adminPassword.c_str())) {
    return true;
  }
  webServer.requestAuthentication();
  return false;
}

bool checkCsrf() {
  if (settings.adminPassword.isEmpty()) {
    return true;
  }
  if (webServer.header("X-CSRF-Token") == csrfTokenText) {
    return true;
  }
  return webServer.hasArg("csrf") && webServer.arg("csrf") == csrfTokenText;
}

String renderIndex() {
  String page = kIndexHtml;
  page.replace("{{CSRF}}", csrfTokenText);
  page.replace("{{VERSION}}", HERU_FIRMWARE_VERSION);
  page.replace("{{FRIENDLY}}", htmlEscape(settings.friendlyName));
  page.replace("{{AP_BANNER}}", apBannerHtml());
  return page;
}

String renderSettings() {
  String page = kSettingsHtml;
  page.replace("{{CSRF}}", csrfTokenText);
  page.replace("{{VERSION}}", HERU_FIRMWARE_VERSION);
  page.replace("{{FRIENDLY}}", htmlEscape(settings.friendlyName));
  page.replace("{{AP_BANNER}}", apBannerHtml());
  page.replace("{{ERROR}}", "");
  page.replace("{{WIFI_SSID}}", htmlEscape(settings.wifiSsid));
  page.replace("{{WIFI_PASS_CLASS}}",
               settings.wifiPassword.isEmpty() ? "" : "set");
  page.replace("{{WIFI_PASS_STATE}}",
               settings.wifiPassword.isEmpty() ? "not set" : "stored");
  page.replace("{{AP_PASS_CLASS}}",
               settings.apPassword.isEmpty() ? "" : "set");
  page.replace("{{AP_PASS_STATE}}",
               settings.apPassword.isEmpty() ? "open AP" : "stored");
  page.replace("{{STATIC_IP_CHECKED}}", checked(settings.staticIp));
  page.replace("{{IP}}", htmlEscape(settings.ip));
  page.replace("{{GATEWAY}}", htmlEscape(settings.gateway));
  page.replace("{{SUBNET}}", htmlEscape(settings.subnet));
  page.replace("{{DNS}}", htmlEscape(settings.dns));
  page.replace("{{NODE_ID}}", htmlEscape(settings.nodeId));
  page.replace("{{FRIENDLY_NAME}}", htmlEscape(settings.friendlyName));
  page.replace("{{MQTT_ENABLED_CHECKED}}", checked(settings.mqttEnabled));
  page.replace("{{MQTT_HOST}}", htmlEscape(settings.mqttHost));
  page.replace("{{MQTT_PORT}}", String(settings.mqttPort));
  page.replace("{{MQTT_USER}}", htmlEscape(settings.mqttUser));
  page.replace("{{MQTT_PASS_CLASS}}",
               settings.mqttPassword.isEmpty() ? "" : "set");
  page.replace("{{MQTT_PASS_STATE}}",
               settings.mqttPassword.isEmpty() ? "not set" : "stored");
  page.replace("{{MQTT_BASE}}", htmlEscape(settings.mqttBaseTopic));
  page.replace("{{MQTT_DISCOVERY_PREFIX}}",
               htmlEscape(settings.mqttDiscoveryPrefix));
  page.replace("{{MQTT_DISCOVERY_CHECKED}}", checked(settings.mqttDiscovery));
  page.replace("{{MODBUS_PORT}}", String(settings.modbusPort));
  page.replace("{{MODBUS_UNIT}}", String(settings.modbusUnitId));
  page.replace("{{POLL_MS}}", String(settings.pollIntervalMs));
  page.replace("{{RESPONSE_TIMEOUT_MS}}", String(settings.responseTimeoutMs));
  page.replace("{{ADMIN_PASS_CLASS}}",
               settings.adminPassword.isEmpty() ? "" : "set");
  page.replace("{{ADMIN_PASS_STATE}}",
               settings.adminPassword.isEmpty() ? "not set" : "stored");
  page.replace("{{OTA_PASS_CLASS}}",
               settings.otaPassword.isEmpty() ? "" : "set");
  page.replace("{{OTA_PASS_STATE}}",
               settings.otaPassword.isEmpty() ? "disabled" : "stored");
  return page;
}

String stateJson() {
  const uint32_t now = millis();
  const bool wifiConnected = WiFi.status() == WL_CONNECTED;
  const String ip =
      apActive ? WiFi.softAPIP().toString() : WiFi.localIP().toString();

  String json = "{\"version\":\"" HERU_FIRMWARE_VERSION "\"";
  json += ",\"node\":\"" + jsonEscape(settings.nodeId) + "\"";
  json += ",\"friendly_name\":\"" + jsonEscape(settings.friendlyName) + "\"";
  json += ",\"uptime\":" + String(now / 1000);
  json += ",\"wifi\":{\"connected\":" + String(boolJson(wifiConnected));
  json += ",\"ap\":" + String(boolJson(apActive));
  json += ",\"ssid\":\"" + jsonEscape(settings.wifiSsid) + "\"";
  json += ",\"ip\":\"" + ip + "\"";
  json += ",\"rssi\":" + String(WiFi.RSSI()) + "}";
  json += ",\"temperatures\":{\"valid\":" +
          String(boolJson(state.temperaturesValid));
  json += ",\"outdoor\":" + String(state.temperatures.outdoor_air_dc / 10.0f, 1);
  json += ",\"extract\":" + String(state.temperatures.extract_air_dc / 10.0f, 1);
  json += ",\"supply\":" + String(state.temperatures.supply_air_dc / 10.0f, 1);
  json += ",\"exhaust\":" + String(state.temperatures.exhaust_air_dc / 10.0f, 1) +
          "}";
  json += ",\"fans\":{\"valid\":" + String(boolJson(state.statusValid));
  json += ",\"supply\":" + String(state.status.supply_fan_rpm);
  json += ",\"extract\":" + String(state.status.extract_fan_rpm) + "}";
  json += ",\"away\":" + String(boolJson(state.status.away));
  json += ",\"boost\":" + String(boolJson(state.status.force));
  json += ",\"radio\":{\"polls\":" + String(state.polls);
  json += ",\"validFrames\":" + String(state.validFrames);
  json += ",\"badFrames\":" + String(state.badFrames);
  json += ",\"timeouts\":" + String(state.timeouts);
  json += ",\"unknownFrames\":" + String(state.unknownFrames);
  json += ",\"lastFrameAge\":" + String(lastFrameAgeSeconds(now)) + "}";
  json += "}";
  return json;
}

String settingsJson() {
  String json = "{\"node_id\":\"" + jsonEscape(settings.nodeId) + "\"";
  json += ",\"friendly_name\":\"" + jsonEscape(settings.friendlyName) + "\"";
  json += ",\"wifi\":{\"ssid\":\"" + jsonEscape(settings.wifiSsid) + "\"";
  json += ",\"password_set\":" + String(boolJson(!settings.wifiPassword.isEmpty()));
  json += ",\"ap_password_set\":" + String(boolJson(!settings.apPassword.isEmpty()));
  json += ",\"static_ip\":" + String(boolJson(settings.staticIp));
  json += ",\"ip\":\"" + jsonEscape(settings.ip) + "\"";
  json += ",\"gateway\":\"" + jsonEscape(settings.gateway) + "\"";
  json += ",\"subnet\":\"" + jsonEscape(settings.subnet) + "\"";
  json += ",\"dns\":\"" + jsonEscape(settings.dns) + "\"}";
  json += ",\"mqtt\":{\"enabled\":" + String(boolJson(settings.mqttEnabled));
  json += ",\"host\":\"" + jsonEscape(settings.mqttHost) + "\"";
  json += ",\"port\":" + String(settings.mqttPort);
  json += ",\"user\":\"" + jsonEscape(settings.mqttUser) + "\"";
  json += ",\"password_set\":" + String(boolJson(!settings.mqttPassword.isEmpty()));
  json += ",\"base_topic\":\"" + jsonEscape(settings.mqttBaseTopic) + "\"";
  json += ",\"discovery\":" + String(boolJson(settings.mqttDiscovery));
  json += ",\"discovery_prefix\":\"" +
          jsonEscape(settings.mqttDiscoveryPrefix) + "\"}";
  json += ",\"modbus\":{\"port\":" + String(settings.modbusPort);
  json += ",\"unit_id\":" + String(settings.modbusUnitId) + "}";
  json += ",\"poll_interval_ms\":" + String(settings.pollIntervalMs);
  json += ",\"response_timeout_ms\":" + String(settings.responseTimeoutMs);
  json += ",\"admin_password_set\":" +
          String(boolJson(!settings.adminPassword.isEmpty()));
  json += ",\"ota_password_set\":" +
          String(boolJson(!settings.otaPassword.isEmpty()));
  json += "}";
  return json;
}

void handleRoot() { sendHtml(200, renderIndex()); }

void handleSettingsGet() {
  if (!checkAuth()) {
    return;
  }
  sendHtml(200, renderSettings());
}

void handleSettingsPost() {
  if (!checkAuth()) {
    return;
  }
  if (!checkCsrf()) {
    sendJson(403, "{\"ok\":false,\"error\":\"invalid csrf token\"}");
    return;
  }

  Settings updated = settings;

  String ssid = webServer.arg("wifi_ssid");
  ssid.trim();
  if (ssid.length() > 32) {
    sendHtml(400, renderMessage("Settings not saved",
                                "The WiFi name must be at most 32 characters."));
    return;
  }
  updated.wifiSsid = ssid;

  if (webServer.hasArg("clear_wifi_password")) {
    updated.wifiPassword = "";
  } else {
    const String password = webServer.arg("wifi_password");
    if (!password.isEmpty()) {
      if (password.length() < 8 || password.length() > 64) {
        sendHtml(400, renderMessage("Settings not saved",
                                    "The WiFi password must be 8 to 64 characters."));
        return;
      }
      updated.wifiPassword = password;
    }
  }

  if (webServer.hasArg("clear_ap_password")) {
    updated.apPassword = "";
  } else {
    const String password = webServer.arg("ap_password");
    if (!password.isEmpty()) {
      if (password.length() < 8 || password.length() > 63) {
        sendHtml(400, renderMessage("Settings not saved",
                                    "The setup AP password must be 8 to 63 characters."));
        return;
      }
      updated.apPassword = password;
    }
  }

  updated.staticIp = webServer.hasArg("static_ip");
  if (updated.staticIp) {
    const String ip = webServer.arg("ip");
    const String gateway = webServer.arg("gateway");
    const String subnet = webServer.arg("subnet");
    const String dns = webServer.arg("dns");
    if (!parseIpv4(ip) || !parseIpv4(gateway) || !parseIpv4(subnet) ||
        !parseIpv4(dns)) {
      sendHtml(400, renderMessage("Settings not saved",
                                  "Fixed IP mode needs a valid IP address, gateway, subnet mask and DNS server."));
      return;
    }
    updated.ip = ip;
    updated.gateway = gateway;
    updated.subnet = subnet;
    updated.dns = dns;
  }

  const String nodeId = sanitizeNodeId(webServer.arg("node_id"));
  if (nodeId.isEmpty() || nodeId.length() > 24) {
    sendHtml(400, renderMessage("Settings not saved",
                                "The node id must be 1 to 24 characters, using a-z, 0-9 and underscore."));
    return;
  }
  updated.nodeId = nodeId;

  String friendlyName = webServer.arg("friendly_name");
  friendlyName.trim();
  if (friendlyName.isEmpty() || friendlyName.length() > 48) {
    sendHtml(400, renderMessage("Settings not saved",
                                "The display name must be 1 to 48 characters."));
    return;
  }
  updated.friendlyName = friendlyName;

  updated.mqttEnabled = webServer.hasArg("mqtt_enabled");
  String mqttHost = webServer.arg("mqtt_host");
  mqttHost.trim();
  if (mqttHost.length() > 63) {
    sendHtml(400, renderMessage("Settings not saved",
                                "The MQTT host must be at most 63 characters."));
    return;
  }
  if (updated.mqttEnabled && mqttHost.isEmpty()) {
    sendHtml(400, renderMessage("Settings not saved",
                                "MQTT is enabled but no broker host is set."));
    return;
  }
  updated.mqttHost = mqttHost;

  uint16_t mqttPort = 0;
  if (!parsePort(webServer.arg("mqtt_port"), mqttPort)) {
    sendHtml(400, renderMessage("Settings not saved",
                                "The MQTT port must be 1 to 65535."));
    return;
  }
  updated.mqttPort = mqttPort;

  const String mqttUser = webServer.arg("mqtt_user");
  if (mqttUser.length() > 63) {
    sendHtml(400, renderMessage("Settings not saved",
                                "The MQTT username must be at most 63 characters."));
    return;
  }
  updated.mqttUser = mqttUser;

  if (webServer.hasArg("clear_mqtt_password")) {
    updated.mqttPassword = "";
  } else {
    const String password = webServer.arg("mqtt_password");
    if (password.length() > 128) {
      sendHtml(400, renderMessage("Settings not saved",
                                  "The MQTT password must be at most 128 characters."));
      return;
    }
    if (!password.isEmpty()) {
      updated.mqttPassword = password;
    }
  }

  String baseTopic = webServer.arg("mqtt_base_topic");
  baseTopic.trim();
  if (!validTopicToken(baseTopic)) {    sendHtml(400, renderMessage("Settings not saved",
                                "The MQTT base topic must be 1 to 32 characters: letters, digits, underscore, hyphen or slash."));
    return;
  }
  updated.mqttBaseTopic = baseTopic;

  String discoveryPrefix = webServer.arg("mqtt_discovery_prefix");
  discoveryPrefix.trim();
  if (!validTopicToken(discoveryPrefix)) {
    sendHtml(400, renderMessage("Settings not saved",
                                "The discovery prefix must be 1 to 32 characters: letters, digits, underscore, hyphen or slash."));
    return;
  }
  updated.mqttDiscoveryPrefix = discoveryPrefix;
  updated.mqttDiscovery = webServer.hasArg("mqtt_discovery");

  uint16_t modbusPort = 0;
  if (!parsePort(webServer.arg("modbus_port"), modbusPort) || modbusPort == 80) {
    sendHtml(400, renderMessage("Settings not saved",
                                "The Modbus port must be 1 to 65535 and cannot be 80, which the web GUI uses."));
    return;
  }
  updated.modbusPort = modbusPort;

  uint16_t modbusUnit = 0;
  if (!parsePort(webServer.arg("modbus_unit"), modbusUnit) || modbusUnit > 247) {
    sendHtml(400, renderMessage("Settings not saved",
                                "The Modbus unit id must be 1 to 247."));
    return;
  }
  updated.modbusUnitId = static_cast<uint8_t>(modbusUnit);

  uint32_t pollInterval = 0;
  if (!parseUint32(webServer.arg("poll_interval_ms"), 250, 60000,
                   pollInterval)) {
    sendHtml(400, renderMessage("Settings not saved",
                                "The poll interval must be 250 to 60000 milliseconds."));
    return;
  }
  updated.pollIntervalMs = pollInterval;

  uint32_t responseTimeout = 0;
  if (!parseUint32(webServer.arg("response_timeout_ms"), 20, 2000,
                   responseTimeout)) {
    sendHtml(400, renderMessage("Settings not saved",
                                "The response timeout must be 20 to 2000 milliseconds."));
    return;
  }
  updated.responseTimeoutMs = responseTimeout;

  if (webServer.hasArg("clear_admin_password")) {
    updated.adminPassword = "";
  } else {
    const String password = webServer.arg("admin_password");
    if (!password.isEmpty()) {
      if (password.length() < 8 || password.length() > 63) {
        sendHtml(400, renderMessage("Settings not saved",
                                    "The admin password must be 8 to 63 characters."));
        return;
      }
      updated.adminPassword = password;
    }
  }

  if (webServer.hasArg("clear_ota_password")) {
    updated.otaPassword = "";
  } else {
    const String password = webServer.arg("ota_password");
    if (!password.isEmpty()) {
      if (password.length() < 8 || password.length() > 63) {
        sendHtml(400, renderMessage("Settings not saved",
                                    "The OTA password must be 8 to 63 characters."));
        return;
      }
      updated.otaPassword = password;
    }
  }

  if (!updated.save()) {
    sendHtml(500, renderMessage("Settings not saved",
                                "The settings could not be written to flash."));
    return;
  }
  settings = updated;
  sendHtml(200, renderMessage(
                   "Settings saved",
                   "The device is restarting. If you changed the network settings, reconnect to the new address."));
  restartAt = millis() + 2000;
}

void handleStatus() { sendJson(200, stateJson()); }

void handleSettingsJson() {
  if (!checkAuth()) {
    return;
  }
  sendJson(200, settingsJson());
}

void handleAway() {
  if (!checkAuth()) {
    return;
  }
  if (!checkCsrf()) {
    sendJson(403, "{\"ok\":false,\"error\":\"invalid csrf token\"}");
    return;
  }
  bool on = false;
  if (!parseOnOff(webServer.arg("on"), on)) {
    sendJson(400, "{\"ok\":false,\"error\":\"use on=0 or on=1\"}");
    return;
  }
  state.status.away = on;
  queueCommand(on ? heru::Command::AwayOn : heru::Command::AwayOff);
  publishState(true);
  sendJson(200, String("{\"ok\":true,\"away\":") + (on ? "true" : "false") +
                   "}");
}

void handleBoost() {
  if (!checkAuth()) {
    return;
  }
  if (!checkCsrf()) {
    sendJson(403, "{\"ok\":false,\"error\":\"invalid csrf token\"}");
    return;
  }
  bool on = false;
  if (!parseOnOff(webServer.arg("on"), on)) {
    sendJson(400, "{\"ok\":false,\"error\":\"use on=0 or on=1\"}");
    return;
  }
  state.status.force = on;
  queueCommand(on ? heru::Command::ForceOn : heru::Command::ForceOff);
  publishState(true);
  sendJson(200, String("{\"ok\":true,\"boost\":") + (on ? "true" : "false") +
                   "}");
}

void handleRestart() {
  if (!checkAuth()) {
    return;
  }
  if (!checkCsrf()) {
    sendJson(403, "{\"ok\":false,\"error\":\"invalid csrf token\"}");
    return;
  }
  sendHtml(200, renderMessage("Restarting",
                              "The device is restarting. This takes a few seconds."));
  restartAt = millis() + 1500;
}

void handleFactoryReset() {
  if (!checkAuth()) {
    return;
  }
  if (!checkCsrf()) {
    sendJson(403, "{\"ok\":false,\"error\":\"invalid csrf token\"}");
    return;
  }
  sendHtml(200, renderMessage(
                   "Factory reset",
                   "All settings are being erased. The setup access point will start in a few seconds."));
  factoryResetPending = true;
  restartAt = millis() + 1500;
}

void handleCaptivePortal() {
  const String host =
      apActive ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
  webServer.sendHeader("Location", "http://" + host + "/", true);
  webServer.send(302, "text/plain", "");
}

void handleNotFound() {
  if (apActive) {
    handleCaptivePortal();
    return;
  }
  webServer.send(404, "text/plain", "Not found");
}

void setupWebServer() {
  const char* headerKeys[] = {"X-CSRF-Token"};
  webServer.collectHeaders(headerKeys, 1);

  webServer.on("/", HTTP_GET, handleRoot);
  webServer.on("/settings", HTTP_GET, handleSettingsGet);
  webServer.on("/settings", HTTP_POST, handleSettingsPost);
  webServer.on("/api/status", HTTP_GET, handleStatus);
  webServer.on("/api/settings", HTTP_GET, handleSettingsJson);
  webServer.on("/api/away", HTTP_POST, handleAway);
  webServer.on("/api/boost", HTTP_POST, handleBoost);
  webServer.on("/api/restart", HTTP_POST, handleRestart);
  webServer.on("/api/factory-reset", HTTP_POST, handleFactoryReset);
  webServer.on("/generate_204", HTTP_GET, handleCaptivePortal);
  webServer.on("/hotspot-detect.html", HTTP_GET, handleCaptivePortal);
  webServer.on("/connecttest.txt", HTTP_GET, handleCaptivePortal);
  webServer.on("/favicon.ico", HTTP_GET, []() { webServer.send(204); });
  webServer.onNotFound(handleNotFound);
  webServer.begin();
}

// ---------------------------------------------------------------------------
// Modbus transport
// ---------------------------------------------------------------------------

void serviceModbus(uint32_t now) {
  if (modbusClient && !modbusClient.connected()) {
    modbusClient.stop();
    modbusRequestLength = 0;
  }
  if (!modbusClient) {
    WiFiClient client = modbusServer.accept();
    if (client) {
      modbusClient = client;
      modbusClient.setNoDelay(true);
      modbusRequestLength = 0;
      lastModbusActivityMs = now;
      Serial.printf("Modbus client %s\n",
                    modbusClient.remoteIP().toString().c_str());
    }
  }
  if (!modbusClient) {
    return;
  }

  while (modbusClient.available()) {
    if (modbusRequestLength >= sizeof(modbusRequestBuffer)) {
      modbusRequestLength = 0;
      modbusClient.stop();
      return;
    }
    modbusRequestBuffer[modbusRequestLength++] =
        static_cast<uint8_t>(modbusClient.read());
    lastModbusActivityMs = now;
  }

  while (modbusRequestLength >= 7) {
    const uint16_t mbapLength =
        (static_cast<uint16_t>(modbusRequestBuffer[4]) << 8) |
        modbusRequestBuffer[5];
    const size_t frameLength = 6 + static_cast<size_t>(mbapLength);
    if (mbapLength < 2 || frameLength > sizeof(modbusRequestBuffer)) {
      modbusRequestLength = 0;
      modbusClient.stop();
      return;
    }
    if (modbusRequestLength < frameLength) {
      break;
    }
    const size_t responseLength =
        modbus::process(modbusRequestBuffer, frameLength, registers,
                        modbusResponseBuffer, sizeof(modbusResponseBuffer));
    if (responseLength > 0) {
      modbusClient.write(modbusResponseBuffer, responseLength);
    }
    const size_t remaining = modbusRequestLength - frameLength;
    memmove(modbusRequestBuffer, modbusRequestBuffer + frameLength, remaining);
    modbusRequestLength = remaining;
  }

  if (now - lastModbusActivityMs > kModbusIdleTimeoutMs) {
    modbusClient.stop();
    modbusRequestLength = 0;
  }
}

// ---------------------------------------------------------------------------
// Factory reset button
// ---------------------------------------------------------------------------

void serviceFactoryResetButton(uint32_t now) {
  if (now < 3000) {
    return;
  }
  if (digitalRead(PIN_FACTORY_RESET) == LOW) {
    if (factoryButtonPressedAt == 0) {
      factoryButtonPressedAt = now;
    } else if (now - factoryButtonPressedAt >= 5000) {
      Serial.println("Factory reset button held: erasing settings");
      Settings::factoryReset();
      delay(100);
      ESP.restart();
    }
  } else {
    factoryButtonPressedAt = 0;
  }
}

// ---------------------------------------------------------------------------
// Setup and loop
// ---------------------------------------------------------------------------

uint32_t makeCsrfToken() {
  const uint64_t mac = ESP.getEfuseMac();
  uint32_t token = static_cast<uint32_t>(mac >> 32) ^
                   static_cast<uint32_t>(mac) ^
                   static_cast<uint32_t>(micros());
  if (token == 0) {
    token = 0x9E3779B9u;
  }
  return token;
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.printf("\nHERU FTX bridge %s\n", HERU_FIRMWARE_VERSION);

  bootMs = millis();
  lastWifiAttemptMs = bootMs;
  pinMode(PIN_FACTORY_RESET, INPUT_PULLUP);

  settings.load();
  snprintf(csrfTokenText, sizeof(csrfTokenText), "%08lx",
           static_cast<unsigned long>(makeCsrfToken()));

  radio.begin();
  uint8_t radioRegisters[10] = {0};
  radio.readRegisters(radioRegisters);
  bool registersMatch = true;
  for (size_t i = 0; i < 10; ++i) {
    if (radioRegisters[i] != kRadioConfig.registers[i]) {
      registersMatch = false;
    }
  }
  Serial.printf("nRF905 config %s:",
                registersMatch ? "matches" : "differs from expected");
  for (size_t i = 0; i < 10; ++i) {
    Serial.printf(" %02X", radioRegisters[i]);
  }
  Serial.println();

  const bool wifiConnected = connectWifi(15000);
  if (!wifiConnected) {
    startAccessPoint();
  }

  setupWebServer();
  modbusServer.begin(settings.modbusPort);
  mqtt.setServer(settings.mqttHost.c_str(), settings.mqttPort);
  mqtt.setBufferSize(1536);
  mqtt.setCallback(mqttCallback);
  setupOta();
  if (wifiConnected) {
    startMdns();
  }

  nextPollMs = millis() + 500;
  Serial.printf("HTTP on port 80, Modbus TCP on port %u, unit id %u\n",
                settings.modbusPort, settings.modbusUnitId);
  if (wifiConnected) {
    Serial.printf("Open http://%s/ or http://%s.local/\n",
                  WiFi.localIP().toString().c_str(),
                  settings.mdnsName().c_str());
  } else if (settings.hasWifi()) {
    Serial.printf("Open http://%s/ after joining the setup AP\n",
                  WiFi.softAPIP().toString().c_str());
  } else {
    Serial.printf("No WiFi configured. Join %s and open http://%s/\n",
                  settings.apSsid().c_str(),
                  WiFi.softAPIP().toString().c_str());
  }
}

void loop() {
  const uint32_t now = millis();

  if (restartAt != 0 && static_cast<int32_t>(now - restartAt) >= 0) {
    if (factoryResetPending) {
      Serial.println("Erasing settings and restarting");
      Settings::factoryReset();
    } else {
      Serial.println("Restarting");
    }
    delay(100);
    ESP.restart();
  }

  serviceFactoryResetButton(now);
  serviceWifi(now);
  serviceRadio(now);
  serviceModbus(now);
  webServer.handleClient();
  if (apActive) {
    dnsServer.processNextRequest();
  }
  if (otaActive) {
    ArduinoOTA.handle();
  }
  serviceMqtt(now);

  delay(1);
}
