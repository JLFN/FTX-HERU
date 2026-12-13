# Troubleshooting

Start with the serial console at 115200 baud:

```bash
.venv/bin/pio device monitor -b 115200
```

A healthy boot prints the firmware version, the nRF905 register readback, the
WiFi result and the HTTP and Modbus ports. When the radio answers it prints
`TX poll status A`, `TX poll status B` and the decoded values.

## The setup access point does not appear

- Hold the BOOT button (GPIO0) for five seconds to erase settings and restart.
- Check that the board is powered and the USB cable carries data, not only
  power.
- The AP name is `HERU-FTX-XXXX`. If several boards are nearby, match the last
  four hex digits of the MAC printed on the serial console.
- The setup access point is open on first boot. If you set an AP password and
  forgot it, factory reset.

## The device does not join WiFi

- The ESP32 supports 2.4 GHz only. A 5 GHz-only SSID will never connect.
- Check the SSID and password; they are case sensitive.
- If the connection fails, the device raises the setup AP after 30 seconds and
  keeps retrying in the background. Join the AP and correct the settings.
- A wrong static IP, gateway or subnet also prevents access. Join the AP, fix
  the values or turn fixed IP off.
- Corporate or guest networks with a captive portal or client isolation may
  block the device.

## I forgot the admin password

Factory reset: hold BOOT for five seconds, or use the Settings page if you are
already authenticated. The reset erases WiFi and MQTT settings too.

## The radio readback differs from the expected configuration

The boot log prints `nRF905 config matches` or `nRF905 config differs from
expected:` followed by ten bytes. All zeros, all `FF`, or a changing pattern
means the ESP32 cannot talk to the module.

- Check 3.3 V and ground. Do not use 5 V.
- Check SCK, MISO, MOSI, CSN, TRX_CE, TXEN, PWR and DR against
  [wiring.md](wiring.md).
- GPIO34 is input-only and is correct for DR; do not add a pull-up to 5 V.
- Fit the 100 nF capacitor at the module.
- Try a lower SPI clock only if you changed it; the default is 1 MHz.
- Some modules are 5 V tolerant on the header but the chip is not. Power the
  module from 3V3.

## No responses from the unit

- The six command frames are specific to the unit the original author owned.
  Another HERU model, another remote revision or another radio channel may
  ignore them.
- Check the serial log for `TX poll status A`; if it appears, the ESP32 is
  transmitting. If no valid frame follows, the unit did not answer.
- Move the bridge closer. The original modules had a range of only a few
  metres because they were tuned for another band.
- Keep the antenna clear of metal and away from the ESP32 antenna.
- If `Radio timeouts` in the dashboard rises continuously, the link or the
  unit is the problem, not Home Assistant.
- The bridge listens while idle. Press a button on the physical remote and look
  for `Unknown frame` or `Remote away/boost` lines. If the remote is heard but
  the unit is not, the unit side or the channel is the issue.

## Temperatures look wrong or negative values are strange

The registers and MQTT values use signed 16-bit tenths of a degree. The
original 2019 code treated them as unsigned and had a commented-out sign
conversion. Compare the dashboard with the unit's own display. If your unit
reports negative temperatures differently, the decode in
`lib/heru_protocol/heru_protocol.cpp` is the place to change, followed by the
tests and the profile.

## Fan speeds stay at zero

The fan values come from the `0x159A` response. If temperatures update but fans
do not, that response is missing. Check the serial log for `TX poll status B`
and a decoded status frame. The current decoder requires at least 30 bytes in
the frame.

## The Modbus client cannot connect

- The default port is 502. Check the Settings page; if it was changed, update
  the client.
- Port 80 is rejected because the web GUI uses it.
- The server accepts any unit id, so a mismatch in the client is not the cause
  of a connection failure, although some clients validate the echoed unit id.
- Only function codes 3, 6 and 16 are implemented. A client that probes other
  functions gets exception 01.
- The server has no authentication and no TLS. A firewall or VLAN can block it.
- Test with a Modbus client from the same network; Home Assistant logs the
  exception code.

## Home Assistant does not create the MQTT entities

- Confirm the MQTT integration is set up in Home Assistant and connected to the
  same broker.
- Check the broker host, port, username and password in the bridge settings.
- Confirm MQTT is enabled and discovery is enabled in the bridge.
- The discovery prefix must match the Home Assistant MQTT integration setting,
  default `homeassistant`.
- Subscribe and look for the retained config messages:

  ```bash
  mosquitto_sub -h BROKER -u USER -P PASSWORD -v \
    -t 'homeassistant/sensor/#' -t 'homeassistant/switch/#' -t 'heru/#'
  ```

- If the node id was changed, old retained discovery messages under the old
  node remain. Clear them with an empty retained payload or remove the old
  device in Home Assistant.
- MQTT discovery messages are retained. If Home Assistant was running before
  the bridge published them, restart the MQTT integration or the bridge.

## OTA does not work

- OTA is disabled when the OTA password is empty. Set at least eight
  characters.
- Use the hostname `heru-ftx-xxxx.local` or the IP address; mDNS may not work
  on every network.
- The computer running PlatformIO must be on the same network and able to reach
  the device. A guest VLAN may block it.
- Port 3232 is used by ArduinoOTA; a firewall can block it.

## The build fails

- Use the pinned versions in `platformio.ini`: `espressif32@9.0.0` and
  `PubSubClient@2.8.0`.
- Remove `.pio` only if the build tree is corrupt; a clean build re-downloads
  dependencies.
- The host tests do not need the ESP32 toolchain:

  ```bash
  .venv/bin/pio test -e native
  ```

- The profile checker needs Python 3 and optionally `jsonschema`:

  ```bash
  python3 tools/check_profile.py
  .venv/bin/pip install jsonschema
  .venv/bin/python tools/check_profile.py
  ```

## Flash usage is close to the limit

The ESP32 build uses about 86 percent of the default 1.31 MB application slot.
OTA still fits because the second slot has the same size, but large additions
need a different partition table. Do not switch to a single-app partition
without deciding that OTA is no longer wanted.

## The device reboots when the radio transmits

This is almost always the power supply. The nRF905 draws a current pulse during
transmit. Use a good USB supply, shorten the wires, and fit the 100 nF capacitor
plus a 10 uF electrolytic across VCC and GND at the module.
