# First-run setup and settings

The firmware keeps every user setting in the ESP32 NVS partition. Nothing is
compiled into the firmware: no WiFi SSID, no MQTT password, no admin password.
The only compile-time values are the hardware pins and the captured radio
configuration in `include/board.h`.

## First boot

With an empty settings store the ESP32 starts a setup access point:

- Network name: `HERU-FTX-XXXX`, where XXXX is the last four hex digits of the
  ESP32 MAC address. The same suffix is used in the mDNS name.
- Password: none on first boot. The access point is open so the setup page is
  reachable. Set an AP password in Settings if you want the setup network
  protected.
- Address: <http://192.168.4.1/>. A captive portal redirects most phones and
  computers to the page automatically.

Open Settings, enter the WiFi network and password, and save. The device
restarts and connects. If the credentials are wrong, it retries for 30 seconds
and then raises the setup access point again while it keeps retrying in the
background.

The ESP32 only supports 2.4 GHz WiFi networks.

## Finding the device

After a successful connection the dashboard is available at:

- `http://heru-ftx-xxxx.local/` using mDNS, and
- the IP address shown on the serial console at 115200 baud.

mDNS is not available on every network. The router's DHCP client list is a
reliable fallback.

## Settings reference

### WiFi

- Network name and password. Leave the password field blank to keep the stored
  value; tick the clear box to switch to an open network.
- Setup access point password. Leave blank to keep; tick the clear box for an
  open setup access point.
- Fixed IP. When enabled, the IP address, gateway, subnet mask and DNS server
  must all be valid IPv4 addresses.

Changing any WiFi setting restarts the device.

### Identity

- Node id: 1 to 24 characters, `a-z`, `0-9` and underscore. It becomes the MQTT
  topic segment and the Home Assistant unique id prefix. Changing it creates a
  new set of Home Assistant entities; remove the old retained discovery topics
  or reset the MQTT integration if you want to clean up the old device.
- Display name: 1 to 48 characters, shown in the dashboard, MQTT device and
  Home Assistant.

### MQTT

- Enable MQTT and set the broker host and port.
- Optional username and password. Leave the password blank to keep the stored
  value; tick the clear box to remove it.
- Base topic, default `heru`. State topics are `<base>/<node>/...`.
- Discovery prefix, default `homeassistant`. Change it only if your Home
  Assistant MQTT integration uses a different prefix.
- Home Assistant discovery toggle.

### Modbus TCP

- Port, default 502. Port 80 is rejected because the web GUI uses it.
- Unit id, default 1. The server accepts any unit id because Modbus TCP clients
  differ in what they put in the MBAP header; the value is documentation.

Changing the port restarts the device.

### Radio timing

- Poll interval, default 1000 ms, allowed 250 to 60000 ms. This is the wait
  between completed poll cycles.
- Response timeout, default 120 ms, allowed 20 to 2000 ms. Each request is
  retried once before the cycle gives up.

The unit's own remote uses a similar request/response cycle. A very short poll
interval increases the chance of colliding with the physical remote.

### Security

- Admin password. When set, `/settings`, `/api/settings`, `/api/away`,
  `/api/boost`, `/api/restart` and `/api/factory-reset` require HTTP basic
  authentication with user `admin`. The read-only dashboard and
  `/api/status` stay public. Set a password on any network you do not fully
  trust.
- OTA password. OTA is enabled only when this is set, with a minimum of eight
  characters. An empty value disables the OTA listener instead of exposing an
  unauthenticated update port.

HTTP basic authentication is not encryption. The web GUI is intended for a
trusted LAN. Do not expose port 80 to the internet.

### Saving

Saving writes the settings to NVS and restarts the device. Settings survive a
power cut and a firmware update. The settings export at `/api/settings` never
contains passwords, only `*_set` booleans.

## Factory reset

Two routes:

1. Settings page, System section, Factory reset. This erases WiFi, MQTT,
   identity, Modbus and security settings.
2. Hold the BOOT button (GPIO0) for five seconds after boot.

After a reset the open setup access point starts again. Set the AP password,
WiFi and admin password from scratch.

## Over-the-air updates

Set an OTA password of at least eight characters, save, and restart. Set
`upload_port` in the `esp32dev_ota` environment to the device, export the same
password, and upload:

```bash
export HERU_OTA_PASSWORD='the password from Settings'
.venv/bin/pio run -e esp32dev_ota -t upload
```

`upload_port` accepts the mDNS name `heru-ftx-xxxx.local` or the IP address.
The password is read from the environment and is not stored in the repository.
If OTA is not needed, leave the password empty; the listener stays disabled.

## Storing secrets

Settings, including passwords, live in the NVS partition in plain form unless
ESP32 flash encryption is enabled. Physical access to the board therefore means
access to the stored credentials. If that matters for your installation, enable
flash encryption and secure boot as part of your build; those are chip-level
options and are outside this repository.
