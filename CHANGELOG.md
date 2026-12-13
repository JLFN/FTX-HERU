# Changelog

## 2.0.0 - 2026-12-13

A full refactor of the 2019 sketches for the ESP32. The original code is kept
unchanged in `legacy/`, on the `legacy` and `master` branches, and at the tag
`v1.0-2019`.

### Added

- PlatformIO project for the ESP32 DevKit (`espressif32@9.0.0`, Arduino
  framework, `PubSubClient@2.8.0`).
- Runtime settings store in NVS. No WiFi, MQTT or admin credentials in source.
- First-boot setup access point with a captive portal, and a settings page for
  WiFi, static IP, identity, MQTT, Modbus, radio timing, admin password and OTA
  password.
- Mobile-friendly dashboard with live temperatures, fan speeds, away and boost
  control, network status and radio counters.
- MQTT publication and Home Assistant MQTT discovery for four temperatures, two
  fans, away and boost switches, and diagnostics, with a last-will availability
  topic and an origin block.
- Radio listener that decodes the physical remote's away and boost frames and
  logs any unknown frame to serial and to `<base>/<node>/raw`, so missing
  buttons can be captured.
- Poll retry (one retry per request) and a non-blocking radio state machine.
- Portable HERU frame library with signed temperature decoding and byte-exact
  tests for all six captured frames.
- Portable Modbus TCP core with function codes 3, 6 and 16, standard exception
  responses, whole-range validation for function 16, and address checks.
- Diagnostics registers: uptime, WiFi RSSI, valid frames, timeouts and last
  frame age.
- Device profile `schema/heru-device.json`, JSON Schemas for the profile and
  the settings export, and `tools/check_profile.py`, which cross-checks the
  profile against `include/board.h`, `include/heru_version.h` and the firmware
  register count.
- Documentation: setup, wiring, protocol, Modbus, Home Assistant, HTTP API and
  troubleshooting.
- Mermaid wiring diagram (`docs/wiring.mmd`) rendered to PNG and SVG with the
  local `mermaid-mcp` CLI.
- Current Home Assistant Modbus YAML in `homeassistant/modbus.yaml`.
- OTA environment in `platformio.ini`; OTA is disabled unless an OTA password
  is set.
- Factory reset from the GUI and by holding BOOT for five seconds.

### Changed

- Target hardware moved from Wemos D1 R2 (ESP8266) to ESP32 DevKit.
- The old blocking Modbus sketch became a non-blocking server that polls the
  radio independently of client requests, so MQTT and the dashboard see fresh
  values too.
- Temperatures are decoded as signed 16-bit tenths of a degree instead of being
  stored in unsigned registers.
- Register mapping preserved for addresses 0 to 7 and 10 to 11, so the 2019
  Home Assistant automations keep working.
- The 2019 `platform: modbus` YAML was replaced with the current `modbus:` hub
  format.

### Removed

- Hard-coded WiFi credentials and the placeholder password from the sketch.
- The unused NRF905 frequency-band switch that ignored its argument.
- Per-byte delays in the SPI receive path.
- Duplicate radio polling triggered by Modbus clients.

### Not changed

- The six captured radio frames, including their unknown trailing checksum.
- The 868 MHz radio configuration that worked in the original build.

### Verified

- `pio test -e native`: 20 of 20 tests pass (8 protocol, 12 Modbus).
- `pio run -e esp32dev`: builds clean with `-Wall -Wextra`.
- `tools/check_profile.py`: passes with `jsonschema` installed, including the
  firmware header cross-checks.
- Firmware 2.0.0 uses 17.2 percent of RAM and 85.9 percent of the 1.31 MB
  application partition.
