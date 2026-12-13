// Hardware definition for the ESP32 DevKit build. These are wiring choices,
// not credentials or user settings; everything the user can change at runtime
// lives in NVS and is edited from the web GUI.
//
// See docs/wiring.md and docs/wiring.svg.

#pragma once

// nRF905 module connections. All signals are 3.3 V.
// The original Wemos D1 R2 mapping is kept in legacy/.
#define PIN_NRF905_CSN 5
#define PIN_NRF905_CE 4    // TRX_CE
#define PIN_NRF905_TXEN 16
#define PIN_NRF905_PWR 17
#define PIN_NRF905_DR 34   // input-only GPIO, which is fine for DR
#define PIN_NRF905_SCK 18
#define PIN_NRF905_MISO 19
#define PIN_NRF905_MOSI 23

#define NRF905_SPI_HZ 1000000

// Ten configuration bytes read back from the original remote logger.
// Byte 0 is 0x75 rather than the 0x76 used by the remote: the original author
// found 0x76 did not work with this module. Bytes 5..8 are the four-byte radio
// address shared by the remote and the unit. Change these only with a new
// capture and a reason.
#define NRF905_CONFIG_REGISTERS \
  { 0x75, 0x0E, 0x44, 0x20, 0x20, 0x6C, 0xD3, 0x5A, 0xE2, 0xD8 }

// The BOOT button on a DevKit is GPIO0. Holding it clears the stored settings.
#define PIN_FACTORY_RESET 0
