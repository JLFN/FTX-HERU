# Home Assistant

There are two ways to connect the bridge to Home Assistant. MQTT discovery is
recommended because the device publishes the entities itself and the only file
you touch is the device's settings page. The manual Modbus path is a fallback.

Do not enable both for the same device. You will get duplicate entities.

## MQTT discovery (recommended)

1. In Home Assistant, set up the MQTT integration and point it at a broker
   (Mosquitto is the usual choice).
2. In the bridge settings, open MQTT, enter the broker host, port, username and
   password, enable MQTT and enable discovery, and save.
3. The bridge connects and publishes retained discovery messages under
   `homeassistant/...`. Home Assistant creates one device named after the
   display name and the entities listed below.

No YAML is needed. The device appears under Settings, Devices and services,
MQTT. If it does not, check the MQTT topic names with a subscriber:

```bash
mosquitto_sub -h BROKER -u USER -P PASSWORD -v -t 'homeassistant/#' -t 'heru/#'
```

### Entities

The node id is `heru_ftx` unless changed. The base topic is `heru` unless
changed, so the examples below use `heru/heru_ftx/...`.

| Entity | Kind | State topic | Register |
| --- | --- | --- | --- |
| Outdoor air | sensor, temperature | `temperature/outdoor_air` | 0 |
| Extract air | sensor, temperature | `temperature/extract_air` | 3 |
| Supply air | sensor, temperature | `temperature/supply_air` | 2 |
| Exhaust air | sensor, temperature | `temperature/exhaust_air` | 1 |
| Supply fan | sensor, rpm | `fan/supply` | 4 |
| Extract fan | sensor, rpm | `fan/extract` | 5 |
| WiFi signal | diagnostic sensor, dBm | `diagnostic/rssi` | 21 |
| Uptime | diagnostic sensor, s | `diagnostic/uptime` | 20 |
| Radio timeouts | diagnostic sensor | `diagnostic/timeouts` | 23 |
| Away mode | switch | `away`, command `away/set` | 10 |
| Boost | switch | `boost`, command `boost/set` | 11 |

The bridge also publishes:

- `heru/heru_ftx/availability`, retained, `online` or `offline`. The MQTT last
  will sets `offline` if the device disappears.
- `heru/heru_ftx/raw`, not retained, one hex frame for each unknown frame heard
  from the physical remote. This is the capture path for learning new buttons.

Sensor values are `unknown` until the first valid radio response. The switch
topics accept `1`, `0`, `on`, `off`, `true` and `false`.

### Changing the node id

If you change the node id, the bridge publishes discovery under the new node
and Home Assistant creates a second device. The old retained discovery messages
stay on the broker. Remove them by publishing an empty retained payload to
each old `.../config` topic, or remove the old device in Home Assistant and
clear the retained topics with an MQTT tool.

### Renaming

The display name is the Home Assistant device name. Renaming it updates the
device on the next discovery publish after a restart. Entity ids are stable
because they are based on the node id and object id, not the display name.

## Manual Modbus fallback

Copy [modbus.yaml](../homeassistant/modbus.yaml) into `configuration.yaml`, or
include it:

```yaml
modbus: !include heru_modbus.yaml
```

Change `host` and `port` to the bridge address. Restart Home Assistant. The
hub creates the same four temperatures, two fans, two state sensors, four
diagnostics and two switches.

The current Home Assistant syntax is a `modbus:` list with a `name`, `type:
tcp`, `host`, `port` and nested `sensors` and `switches`. The 2019 file used
`sensor:` with `platform: modbus`, which has been removed. It is preserved only
in `legacy/heru_ftx.yaml`.

Some notes on the manual path:

- `slave: 1` matches the default unit id. The bridge accepts any unit id.
- `data_type: int16` with `scale: 0.1` is explicit. The old `data_type: int` is
  deprecated and now maps to `int16`.
- `verify` on the switches reads the same register back, so the switch state is
  not optimistic.
- Modbus entities are not grouped into one Home Assistant device by this YAML;
  MQTT discovery does group them.

## Example automation

A thirty-minute boost, using the MQTT switch. Adjust the entity id to the one
Home Assistant generated:

```yaml
script:
  heru_boost_30:
    alias: "HERU boost for 30 minutes"
    sequence:
      - action: switch.turn_on
        target:
          entity_id: switch.heru_ftx_boost
      - delay: "00:30:00"
      - action: switch.turn_off
        target:
          entity_id: switch.heru_ftx_boost
    mode: restart
```

The same thing with the manual Modbus switch is identical, because the entity
domain is still `switch`.

## Availability and polling

The bridge polls the unit about once per second and publishes retained state
every five seconds. Home Assistant sees a value within a few seconds of the
poll. If the radio stops answering, the last values remain but the radio
timeout counter increases; the availability topic only goes `offline` when the
bridge itself loses MQTT, not when the unit stops answering.

A `HERU radio timeouts` increase with no new values means the radio link or the
unit is the problem, not Home Assistant.
