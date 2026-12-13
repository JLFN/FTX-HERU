# Radio protocol

Everything here comes from traffic captured in 2019 with the logger sketch that
is preserved in `legacy/HERU_radio_logger/`. The unit and remote addresses, the
command numbers and the response offsets are those the original author read from
that capture and used in `legacy/modbusslave_to_HERU_radio/`.

## Frame layout

The nRF905 payload is configured as 32 bytes. The application frame inside it
starts with a length byte:

```mermaid
flowchart LR
  L["length<br/>1 byte"] --> D["destination<br/>4 bytes"] --> S["source<br/>3 bytes"] --> C["command<br/>2 bytes"] --> P["payload<br/>0 to 20 bytes"] --> K["checksum<br/>2 bytes"]
```

| Offset | Size | Meaning |
| --- | --- | --- |
| 0 | 1 | Number of bytes that follow, excluding this byte |
| 1 | 4 | Destination application address |
| 5 | 3 | Source application address |
| 8 | 2 | Command, big endian |
| 10 | 0 to 20 | Command payload |
| end - 2 | 2 | Vendor checksum |

A frame is between 12 and 32 bytes. The destination address of the unit is
`CC 64 4A B0`; the remote address is `04 D9 A9`. The nRF905 hardware address
shared by the devices is `6C D3 5A E2`, which is stored in configuration
registers 5 to 8.

## Captured commands

All six frames below were sent by the original remote. The bridge transmits
them unchanged, including the trailing checksum.

| Name | Command | Hex frame | Expected answer |
| --- | --- | --- | --- |
| Poll A | `0x019A` | `0B CC 64 4A B0 04 D9 A9 01 9A 86 58` | `0x159B` temperatures |
| Poll B | `0x019B` | `0B CC 64 4A B0 04 D9 A9 01 9B 96 79` | `0x159A` state |
| Away on | `0x0241` | `0C CC 64 4A B0 04 D9 A9 02 41 01 29 E2` | none |
| Away off | `0x0241` | `0C CC 64 4A B0 04 D9 A9 02 41 00 39 C3` | none |
| Boost on | `0x0240` | `0C CC 64 4A B0 04 D9 A9 02 40 01 1A D3` | none |
| Boost off | `0x0240` | `0C CC 64 4A B0 04 D9 A9 02 40 00 0A F2` | none |

"Away" is bortaläge in the original code; "boost" is forcering. Away on and
away off share command `0x0241` and differ only in the payload byte. The same
is true for boost and `0x0240`.

## Response decoding

The original logger decoded two responses. Offsets are measured from the first
byte of the frame, so the first payload byte is at offset 10.

### `0x159B`: temperatures

| Field | Offset | Type | Scale | Unit | Original name |
| --- | --- | --- | --- | --- | --- |
| Outdoor air | 10 | int16 big endian | 0.1 | °C | uteluft in |
| Extract air | 12 | int16 big endian | 0.1 | °C | franluft hus |
| Supply air | 14 | int16 big endian | 0.1 | °C | tilluft hus |
| Exhaust air | 16 | int16 big endian | 0.1 | °C | avluft ut |

The values are read as signed 16-bit integers in tenths of a degree. The
original code stored them in unsigned holding registers and carried a
commented-out sign conversion, so the signed reading is the sensible
interpretation but has not been checked against a sub-zero display. Verify it
before relying on negative outdoor temperatures.

### `0x159A`: state

| Field | Offset | Type | Unit | Original name |
| --- | --- | --- | --- | --- |
| Boost | 17 | uint8, 0 or 1 | | forcering |
| Away | 19 | uint8, 0 or 1 | | bortaläge |
| Supply fan | 26 | uint16 big endian | rpm | tilluftsfläkt |
| Extract fan | 28 | uint16 big endian | rpm | frånluftsfläkt |

The original code reads the fan values into `int` and the flags into
`unsigned char`; the units are assumed to be rpm from the original Home
Assistant YAML and comments.

## The checksum is unknown

The last two bytes are an application-level vendor checksum. They are not the
nRF905 on-air CRC: the radio's own CRC is enabled in configuration byte 9 and is
checked and stripped by the hardware before the payload reaches the
application.

A brute-force search over all 65536 16-bit CRC polynomials, with initial values
`0x0000` and `0xFFFF`, final XOR values `0x0000` and `0xFFFF`, both bit orders,
and the data bytes before the checksum, did not reproduce any of the six
captured frames. That does not prove no algorithm exists, but it rules out the
common CRC16 variants and means the safe implementation is to replay captured
frames byte for byte.

Consequences:

- The bridge can only send functions whose frames were captured.
- A new button on the remote has to be captured and added to the firmware; it
  cannot be generated from a command number and a value.
- The profile records `checksumAlgorithm: "unknown"` and the validator accepts
  that, because inventing one would be worse than documenting the gap.

## Polling state machine

The bridge alternates the two request frames and listens while it waits:

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> AwaitTemperatures: send 0x019A
    AwaitTemperatures --> AwaitStatus: 0x159B received
    AwaitTemperatures --> AwaitTemperatures: timeout, retry once
    AwaitTemperatures --> AwaitStatus: second timeout
    AwaitStatus --> Idle: 0x159A received
    AwaitStatus --> AwaitStatus: timeout, retry once
    AwaitStatus --> Idle: second timeout
    Idle --> Idle: queued away or boost sent
```

Defaults are a 1000 ms idle gap between cycles and a 120 ms response timeout,
both editable in the web GUI. A queued away or boost command is sent when the
radio is idle, then the next poll waits 150 ms.

## Listening and two-way operation

The nRF905 is half duplex: it transmits or receives, never both. The driver
switches with TXEN and TRX_CE. While the bridge is transmitting it is deaf, and
a remote frame sent in that window is lost. The unit itself does not care which
device sends a valid frame, so the physical remote and the bridge can both
control it; when both act at once, the last command wins and the next poll
reports the actual state.

When the bridge is idle it listens. It decodes the two known responses and the
away and boost frames from the physical remote, and publishes anything else as:

- a serial line beginning with `Unknown frame`, including the full hex and both
  addresses, and
- a non-retained MQTT message at `<base>/<node>/raw`.

The original decoder ignored the destination and source fields of responses.
The new listener prints them, which is the first step to verifying which
address the unit puts in its replies. Until that is captured, the firmware
decodes by command number and length, not by address.

## Adding a learned command

1. Open the serial monitor at 115200 and watch for `Unknown frame`.
2. Press the missing button on the physical remote while the bridge is listening.
3. Copy the whole hex frame.
4. Add it to `lib/heru_protocol/heru_protocol.cpp` as a byte array, add the
   command to the `Command` enum and the switch functions, and add a byte-exact
   test to `test/test_protocol/`.
5. Add the command to `schema/heru-device.json` and give it a name and
   description.
6. Run `pio test -e native` and `python3 tools/check_profile.py`, then rebuild.

If the new function is a write to the unit, expose it through MQTT and the GUI
in the same way as away and boost; the command queue only needs the new frame.

## What is not verified

- The application checksum algorithm.
- The destination and source fields of the unit's replies.
- Whether below-zero temperatures are two's complement tenths.
- Whether the fan values are rpm rather than a percentage or a raw tachometer
  count.
- Any remote function beyond the six captured commands.

The device profile marks the last four as open questions through descriptions
and the checksum note rather than pretending they are settled.
