# HERU FTX bridge for ESP32

A 2026 refactor of the 2019 HERU FTX reverse-engineering project. An ESP32
DevKit talks to a HERU FTX ventilation unit through a 3.3 V nRF905 radio,
presents the measurements over Modbus TCP, MQTT and a small web dashboard, and
can send the away and boost commands the original remote sends.

No WiFi or MQTT credentials are compiled into the firmware. First boot starts a
setup access point; everything is stored in NVS and edited from the web GUI.

![Wiring diagram](docs/wiring.png)

## What it does

- Polls the unit for four temperatures and two fan speeds.
- Mirrors away (bortaläge) and boost (forcering) state and control.
- Serves a mobile-friendly dashboard with live values and on/off buttons.
- Exposes a Modbus TCP server with the original register layout plus diagnostics.
- Publishes Home Assistant MQTT discovery, so HA creates the entities itself.
- Listens to the physical remote while idle and logs unknown frames, so the
  remaining buttons can be captured and added as replayed commands.
- Supports over-the-air updates when an OTA password is set.
- Can be factory reset from the GUI or by holding the BOOT button for five
  seconds.

The radio link is half duplex. The bridge impersonates the remote for the six
frames that were captured in 2019. The trailing two bytes of those frames are a
vendor checksum that no standard CRC16 reproduces, so frames are replayed byte
for byte instead of rebuilt. See [docs/protocol.md](docs/protocol.md).

## Hardware

- ESP32 DevKit, ESP32-WROOM-32 (the `esp32dev` PlatformIO board).
- nRF905 module, 3.3 V. The common Chinese modules are often tuned for a
  different band than the unit; the original author measured a range of a few
  metres. The firmware is configured for the EUROPE 868 MHz setting that worked
  in the original build.
- A 100 nF ceramic capacitor across VCC and GND, close to the module.
- No connection to the ventilation unit itself. Control is over the radio only.

| ESP32 pin | nRF905 pin | Direction | Purpose |
| --- | --- | --- | --- |
| 3V3 | VCC | power | 3.3 V only, never 5 V |
| GND | GND | ground | common ground |
| GPIO18 | SCK | ESP32 to module | SPI clock |
| GPIO19 | MISO | module to ESP32 | SPI data in |
| GPIO23 | MOSI | ESP32 to module | SPI data out |
| GPIO5 | CSN | ESP32 to module | chip select |
| GPIO4 | TRX_CE | ESP32 to module | TX/RX enable |
| GPIO16 | TXEN | ESP32 to module | TX select |
| GPIO17 | PWR | ESP32 to module | power on |
| GPIO34 | DR | module to ESP32 | data ready, input-only pin |

Full notes and the diagram source are in [docs/wiring.md](docs/wiring.md). The
pin definitions live in `include/board.h`.

The Mermaid source is [docs/wiring.mmd](docs/wiring.mmd). The image above was
rendered from it with the local mermaid-mcp CLI; the exact command is in
[docs/wiring.md](docs/wiring.md).

## Quick start

1. Install PlatformIO, either the VS Code extension or the CLI:

   ```bash
   python3 -m venv .venv
   .venv/bin/pip install platformio
   ```

2. Wire the module as above and flash:

   ```bash
   .venv/bin/pio run -e esp32dev -t upload
   .venv/bin/pio device monitor -b 115200
   ```

3. On first boot there are no WiFi credentials. The ESP32 starts an open access
   point named `HERU-FTX-XXXX`, where XXXX is the last four hex digits of its
   MAC address. Set an AP password in Settings if you want the setup network
   protected.

4. Join that network and open <http://192.168.4.1/>. Most phones and computers
   show the setup page automatically. Enter your WiFi network and password in
   Settings, then save. The device restarts.

5. Find the dashboard at `http://heru-ftx-xxxx.local/` or at the address shown
   on the serial console. Open Settings and set an admin password. Without one,
   anyone on the LAN can change settings and operate away and boost.

6. Optional: enter your MQTT broker in Settings and enable discovery. Home
   Assistant will create the device and its entities automatically.

The complete first-run and settings guide is [docs/setup.md](docs/setup.md).

## Modbus TCP

The server listens on port 502 by default and accepts any unit id. The original
register addresses are unchanged:

| Address | Value | Type | Scale | Access |
| --- | --- | --- | --- | --- |
| 0 | Outdoor air (uteluft in) | int16 | 0.1 °C | read |
| 1 | Exhaust air (avluft ut) | int16 | 0.1 °C | read |
| 2 | Supply air (tilluft hus) | int16 | 0.1 °C | read |
| 3 | Extract air (franluft hus) | int16 | 0.1 °C | read |
| 4 | Supply fan | uint16 | rpm | read |
| 5 | Extract fan | uint16 | rpm | read |
| 6 | Away state | uint16 | 0/1 | read |
| 7 | Boost state | uint16 | 0/1 | read |
| 10 | Away command | uint16 | 0/1 | read/write |
| 11 | Boost command | uint16 | 0/1 | read/write |
| 20 | Uptime | uint16 | seconds | read |
| 21 | WiFi RSSI | int16 | dBm | read |
| 22 | Valid radio frames | uint16 | count | read |
| 23 | Radio timeouts | uint16 | count | read |
| 24 | Last frame age | uint16 | seconds | read |

Function codes 3, 6 and 16 are implemented, with standard exception responses.
The full map and examples are in [docs/modbus.md](docs/modbus.md).

## Home Assistant

MQTT discovery is the recommended path and needs no YAML. Enable MQTT in the
device settings; the device publishes retained discovery messages and a
last-will availability topic. Home Assistant creates four temperature sensors,
two fan sensors, away and boost switches, and diagnostics.

If you prefer Modbus, [homeassistant/modbus.yaml](homeassistant/modbus.yaml)
contains a current (2026) configuration. The old 2019 YAML with
`platform: modbus` no longer works in Home Assistant and is kept only in
`legacy/`.

Details: [docs/home-assistant.md](docs/home-assistant.md).

## Web interface

- `/` shows live temperatures, fan speeds, away and boost state, network status
  and radio counters. It refreshes every two seconds.
- `/settings` edits WiFi, static IP, identity, MQTT, Modbus, radio timing and
  passwords.
- `/api/status` returns the live state as JSON.
- `/api/settings` returns the settings with passwords masked.

The HTTP API, basic authentication and CSRF token are documented in
[docs/http-api.md](docs/http-api.md). Passwords are stored in NVS; they are not
encrypted at rest unless the ESP32 flash encryption feature is enabled.

## Radio protocol and learning new buttons

The frame layout, the six captured commands and the response field offsets are
documented in [docs/protocol.md](docs/protocol.md). The machine-readable
profile is [schema/heru-device.json](schema/heru-device.json), validated by
[schema/heru-device.schema.json](schema/heru-device.schema.json).

When the bridge is not polling it listens. Frames from the physical remote are
decoded for away and boost; other unknown frames are printed on the serial
console and published to `<base>/<node>/raw`. To add a new remote button:

1. Open the serial monitor at 115200 baud.
2. Press the button on the physical remote.
3. Copy the complete hex frame from the `Unknown frame` line.
4. Add it to `lib/heru_protocol/heru_protocol.cpp` and the device profile, add
   a byte-exact test in `test/test_protocol/`, then rebuild and flash.

The bridge cannot generate a new frame by itself because the application
checksum is not known. A frame must be captured from a real remote.

## Development

```bash
.venv/bin/pio test -e native        # 20 protocol and Modbus tests
.venv/bin/pio run -e esp32dev       # firmware build
python3 tools/check_profile.py      # schema and firmware cross-checks
```

Install `jsonschema` in the same environment to enable JSON Schema validation:

```bash
.venv/bin/pip install jsonschema
.venv/bin/python tools/check_profile.py
```

The profile validator also compares the profile against `include/board.h`,
`include/heru_version.h` and the Modbus register count in `src/main.cpp`, so
documentation and firmware cannot drift silently.

Verified on 2026-12-13 with PlatformIO Core 6.2.0, `espressif32@9.0.0` and
firmware 2.0.0. The host suite passes 20 of 20 tests.

## Branches

- `dev` is this 2026 refactor and the development line.
- `legacy` is the original 2019 code, also tagged `v1.0-2019`.
- `master` still points at the original commit until `dev` is promoted.

The `legacy/` directory on `dev` contains the same original sketches, YAML and
Swedish readme, so the old material travels with the new branch.

## Repository layout

```text
include/            board pins, radio registers, version
lib/heru_protocol/  portable frame parser and captured commands
lib/modbus_tcp/     portable Modbus TCP server core
lib/nrf905/         ESP32 nRF905 driver
src/                firmware, settings store, web UI
test/               host tests for protocol and Modbus
schema/             device profile, JSON Schema, settings schema
docs/               setup, wiring, protocol, Modbus, HA, HTTP, troubleshooting
tools/              profile validator
homeassistant/      manual Modbus YAML fallback
legacy/             the original 2019 sketches, YAML and Swedish readme
```

## Safety

The ventilation unit is mains powered. This project only talks to it over the
radio and does not require opening it. Do not open the unit unless you are
qualified to work on mains equipment.

The nRF905 is a 3.3 V part. Powering it from 5 V can destroy it. Keep the
antenna clear of metal; the original modules had a range of only a few metres.

The firmware replays captured control frames. Verify that away and boost behave
as expected before relying on the bridge, and do not treat it as a safety or
frost-protection device.

## Credits and license

The original 2019 code, wiring notes and reverse engineering are by JLFN. They
are preserved unchanged in [legacy/](legacy/) together with the original
Swedish [README](legacy/README.sv.md). The checksum, protocol details and
limitations documented here come from that work.

No license file is included in this repository. Add one before redistributing
or accepting contributions.
