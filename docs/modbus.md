# Modbus TCP register map

The firmware runs a Modbus TCP server. Defaults are port 502 and unit id 1,
both editable in the web GUI. The server accepts any unit id in the MBAP
header and echoes it, because Modbus TCP clients differ in what they send. The
configured unit id is documentation.

The register addresses and the 0.1 °C scale are the same as the 2019 Home
Assistant YAML, so existing automations keep working. The diagnostics at 20 to
24 are new.

## Holding registers

| Address | Name | Type | Scale | Unit | Access | Description |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | outdoor_air | int16 | 0.1 | °C | read | Uteluft in, outside air entering the unit |
| 1 | exhaust_air | int16 | 0.1 | °C | read | Avluft ut, air exhausted outdoors |
| 2 | supply_air | int16 | 0.1 | °C | read | Tilluft hus, air supplied to the house |
| 3 | extract_air | int16 | 0.1 | °C | read | Franluft hus, air extracted from the house |
| 4 | supply_fan_rpm | uint16 | 1 | rpm | read | Tilluftsfläkt speed |
| 5 | extract_fan_rpm | uint16 | 1 | rpm | read | Frånluftsfläkt speed |
| 6 | away | uint16 | 1 | 0/1 | read | Away mode reported by the unit |
| 7 | boost | uint16 | 1 | 0/1 | read | Forced operation reported by the unit |
| 10 | away_command | uint16 | 1 | 0/1 | read/write | Write 1 for away on, 0 for away off |
| 11 | boost_command | uint16 | 1 | 0/1 | read/write | Write 1 for boost on, 0 for boost off |
| 20 | uptime_seconds | uint16 | 1 | s | read | Seconds since boot, wrapping at 65536 |
| 21 | wifi_rssi | int16 | 1 | dBm | read | WiFi signal strength |
| 22 | valid_frames | uint16 | 1 | count | read | Valid radio frames, wrapping at 65536 |
| 23 | radio_timeouts | uint16 | 1 | count | read | Poll timeouts, wrapping at 65536 |
| 24 | last_frame_age_seconds | uint16 | 1 | s | read | Age of the last valid frame; 65535 means none yet |

Addresses 8, 9, 12 to 19 and 25 to 31 are inside the 32-register bank and read
as zero. Writing any address other than 10 or 11 returns exception 02, illegal
data address.

The temperature registers are signed 16-bit values in tenths of a degree. A
Home Assistant sensor with `data_type: int16` and `scale: 0.1` shows them
correctly. The original YAML used `data_type: int`; in current Home Assistant
that is silently treated as `int16`, but this documentation uses the explicit
type.

## Function codes

| Code | Function | Limits |
| --- | --- | --- |
| 3 | Read holding registers | 1 to 125 registers |
| 6 | Write single register | Only addresses 10 and 11 |
| 16 | Write multiple registers | 1 to 123 registers; the whole range is validated before any write |

Unsupported function codes return exception 01. A write to a read-only address
returns 02. A zero quantity, an oversized quantity, a byte-count mismatch or a
malformed request length returns 03. A device-side write failure returns 04.
The write-multiple path never leaves a partial update: every address is checked
before the first write.

## A read example

Read eight registers starting at 0, unit id 1, transaction 1:

```text
request:  00 01 00 00 00 06 01 03 00 00 00 08
response: 00 01 00 00 00 13 01 03 10 <16 data bytes>
```

The response length field is 19 (`0x13`): one unit byte plus an 18-byte PDU.
The first data register is the outdoor temperature, big endian, in tenths of a
degree.

## Write examples

Away on, transaction 2:

```text
request:  00 02 00 00 00 06 01 06 00 0A 00 01
response: 00 02 00 00 00 06 01 06 00 0A 00 01
```

Boost off with function 16, transaction 3, two registers at 10 and 11:

```text
request:  00 03 00 00 00 0B 01 10 00 0A 00 02 04 00 00 00 00
response: 00 03 00 00 00 06 01 10 00 0A 00 02
```

Writing away or boost updates the cached state immediately and queues the
matching captured radio frame. The next successful poll replaces the cached
state with the unit's own report, so a command that was not accepted is
corrected automatically.

## Home Assistant

The full manual configuration is in
[`homeassistant/modbus.yaml`](../homeassistant/modbus.yaml). A minimal sensor
and switch look like this:

```yaml
modbus:
  - name: heru_ftx
    type: tcp
    host: 192.168.1.226
    port: 502
    sensors:
      - name: "HERU outdoor air"
        unique_id: heru_outdoor_air
        slave: 1
        address: 0
        input_type: holding
        data_type: int16
        scale: 0.1
        precision: 1
        unit_of_measurement: "°C"
        device_class: temperature
        state_class: measurement
    switches:
      - name: "HERU away mode"
        unique_id: heru_away
        slave: 1
        address: 10
        write_type: holding
        command_on: 1
        command_off: 0
        verify:
          input_type: holding
          address: 10
          state_on: 1
          state_off: 0
```

The `slave` key is unchanged in current Home Assistant; `device_address` is
the newer spelling and behaves the same. Use one of them, not both.

## Security

Modbus TCP has no authentication and no encryption. Run it only on a trusted
LAN, do not forward port 502 from the internet, and use firewall rules if the
network is shared. The web GUI admin password does not protect Modbus.

## Ports

The web GUI uses TCP port 80. The Modbus port must be different; the settings
page rejects 80. If the port is changed, the device must restart before the new
listener is used.
