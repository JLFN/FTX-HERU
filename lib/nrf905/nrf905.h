// Minimal nRF905 driver for the ESP32 Arduino core.
//
// The register sequence follows the driver that was proven against the HERU
// unit (legacy/HERU_radio_logger/NRF905.cpp). The changes here are limited to
// ESP32 SPI transactions, configuration supplied by the caller, deterministic
// padding of the fixed 32-byte payload, and a receive path that never blocks.

#pragma once

#include <Arduino.h>
#include <SPI.h>

class Nrf905 {
 public:
  struct Pins {
    uint8_t csn;
    uint8_t ce;    // TRX_CE
    uint8_t txen;  // TXEN
    uint8_t pwr;   // PWR
    uint8_t dr;    // DR, an output from the radio
    uint8_t sck;
    uint8_t miso;
    uint8_t mosi;
  };

  struct Config {
    uint8_t registers[10];
  };

  Nrf905(SPIClass& spi, const Pins& pins, const Config& config,
         uint32_t spi_hz);

  // Powers the radio, writes the configuration and enters receive mode.
  void begin();

  // Sends one application frame. The frame must be at most 32 bytes. The
  // remainder of the fixed-width radio payload is padded with zeros.
  bool send(const uint8_t* frame, size_t length);

  // Reads one payload when DR is high. Returns the number of bytes copied, or
  // 0 when no packet is waiting. The nRF905 payload width is 32 bytes, so a
  // caller buffer smaller than that is filled and the rest is discarded.
  size_t receive(uint8_t* buffer, size_t capacity);

  bool isDataReady() const;

  // Reads the ten configuration registers back for diagnostics.
  void readRegisters(uint8_t out[10]);

  void startReceive();

  const Config& config() const { return config_; }

 private:
  void setStandby();
  void writeConfig();
  void writePayload(const uint8_t* frame, size_t length);
  void writeTxAddress();

  SPIClass& spi_;
  Pins pins_;
  Config config_;
  uint32_t spi_hz_;
};
