# Wiring the ESP32 to the nRF905

The visible diagram is rendered from [`wiring.mmd`](wiring.mmd) by the
`mermaid-mcp` CLI. The source is Mermaid; the PNG and SVG are the rendered
artifacts.

![ESP32 to nRF905 wiring](wiring.png)

## Rendering

```bash
SRC="$(cat docs/wiring.mmd)"
mermaid-mcp validate --source="$SRC"
mermaid-mcp render --source="$SRC" --format png \
  --width 1500 --height 760 --output docs/wiring.png
mermaid-mcp render --source="$SRC" --format svg --output docs/wiring.svg
```

`mermaid-mcp validate` must print `"valid": true` before rendering. The render
JSON names the cache path and the byte count; `--output` also copies the
artifact next to the source. The SVG and PNG are regenerated from the same
`.mmd` file, so the diagram has one source of truth.

## Pin table

| ESP32 DevKit | nRF905 module | Signal direction | Notes |
| --- | --- | --- | --- |
| 3V3 | VCC | power | 3.3 V only. A 5 V supply can destroy the module. |
| GND | GND | ground | Common ground is required. |
| GPIO18 | SCK | ESP32 to module | SPI clock. |
| GPIO19 | MISO | module to ESP32 | SPI data into the ESP32. |
| GPIO23 | MOSI | ESP32 to module | SPI data out of the ESP32. |
| GPIO5 | CSN | ESP32 to module | Chip select, active low. |
| GPIO4 | TRX_CE | ESP32 to module | Transmit/receive enable. |
| GPIO16 | TXEN | ESP32 to module | Transmit select. |
| GPIO17 | PWR | ESP32 to module | Power up. |
| GPIO34 | DR | module to ESP32 | Data ready. GPIO34 is input-only, which is fine. |

The firmware uses SPI mode 0 at 1 MHz. The pin numbers are defined once in
`include/board.h` and mirrored in `schema/heru-device.json`; the profile checker
compares them.

## Power and decoupling

- Use the ESP32 3V3 pin, not 5 V.
- Fit a 100 nF ceramic capacitor directly between VCC and GND at the module.
- If the module browns out when transmitting, add a 10 uF electrolytic in
  parallel and check the USB supply.
- Keep the antenna away from metal, the ESP32 antenna and the power supply.
  These modules are often tuned for another band, and the original author
  measured a range of only a few metres.

## Factory reset button

The DevKit BOOT button is on GPIO0. Hold it for five seconds after boot to erase
the NVS settings and return to the setup access point. The serial console prints
progress at 115200 baud. The same action is available from the Settings page.

## Original ESP8266 wiring

The 2019 build used a Wemos D1 R2. Its mapping is preserved in
`legacy/README.sv.md`:

| Wemos D1 mini | nRF905 |
| --- | --- |
| D0 | DR |
| D1 | CE |
| D2 | TXEN |
| D3 | PWR |
| D5 | SCK |
| D6 | MISO |
| D7 | MOSI |
| D8 | CSN |
| 3V3 | VCC |
| GND | GND |

The new firmware targets the ESP32 only. The ESP8266 sketches remain in
`legacy/` for reference.
