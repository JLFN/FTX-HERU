#include "nrf905.h"

namespace {

// nRF905 SPI instructions.
constexpr uint8_t kWriteConfig = 0x00;
constexpr uint8_t kReadConfig = 0x10;
constexpr uint8_t kWriteTxPayload = 0x20;
constexpr uint8_t kWriteTxAddress = 0x22;
constexpr uint8_t kReadRxPayload = 0x24;

// The captured configuration sets the payload width to 32 bytes (register
// bytes 3 and 4 are 0x20 0x20).
constexpr size_t kPayloadWidth = 32;

// The nRF905 datasheet requires at least 650 microseconds for a mode change.
// The original firmware used 800 microseconds and a 1 ms transmit pulse; the
// values here keep that timing and add a small margin.
constexpr uint16_t kModeSwitchUs = 800;
constexpr uint16_t kTxPulseMs = 2;

}  // namespace

Nrf905::Nrf905(SPIClass& spi, const Pins& pins, const Config& config,
               uint32_t spi_hz)
    : spi_(spi), pins_(pins), config_(config), spi_hz_(spi_hz) {}

void Nrf905::begin() {
  pinMode(pins_.csn, OUTPUT);
  digitalWrite(pins_.csn, HIGH);  // SPI disabled

  pinMode(pins_.dr, INPUT);

  pinMode(pins_.pwr, OUTPUT);
  digitalWrite(pins_.pwr, HIGH);  // power on

  pinMode(pins_.ce, OUTPUT);
  digitalWrite(pins_.ce, LOW);  // standby

  pinMode(pins_.txen, OUTPUT);
  digitalWrite(pins_.txen, LOW);  // receive mode select

  spi_.begin(pins_.sck, pins_.miso, pins_.mosi, pins_.csn);
  delay(3);

  writeConfig();
  startReceive();
}

bool Nrf905::send(const uint8_t* frame, size_t length) {
  if (frame == nullptr || length == 0 || length > kPayloadWidth) {
    return false;
  }

  // Standby with TX select before loading the payload, as in the proven
  // legacy sequence.
  setStandby();
  digitalWrite(pins_.txen, HIGH);
  delay(1);

  writePayload(frame, length);
  writeTxAddress();

  digitalWrite(pins_.ce, HIGH);
  delay(kTxPulseMs);
  digitalWrite(pins_.ce, LOW);
  digitalWrite(pins_.txen, LOW);
  startReceive();
  return true;
}

size_t Nrf905::receive(uint8_t* buffer, size_t capacity) {
  if (buffer == nullptr || capacity == 0 || !isDataReady()) {
    return 0;
  }

  digitalWrite(pins_.ce, LOW);  // standby before reading the payload
  delayMicroseconds(20);

  uint8_t raw[kPayloadWidth];
  spi_.beginTransaction(SPISettings(spi_hz_, MSBFIRST, SPI_MODE0));
  digitalWrite(pins_.csn, LOW);
  spi_.transfer(kReadRxPayload);
  for (size_t i = 0; i < kPayloadWidth; ++i) {
    raw[i] = spi_.transfer(0x00);
  }
  digitalWrite(pins_.csn, HIGH);
  spi_.endTransaction();

  // Toggling CE back high returns to receive mode and clears DR.
  startReceive();

  const size_t copied = capacity < kPayloadWidth ? capacity : kPayloadWidth;
  memcpy(buffer, raw, copied);
  return copied;
}

bool Nrf905::isDataReady() const {
  return digitalRead(pins_.dr) == HIGH;
}

void Nrf905::readRegisters(uint8_t out[10]) {
  spi_.beginTransaction(SPISettings(spi_hz_, MSBFIRST, SPI_MODE0));
  digitalWrite(pins_.csn, LOW);
  spi_.transfer(kReadConfig);
  for (size_t i = 0; i < 10; ++i) {
    out[i] = spi_.transfer(0x00);
  }
  digitalWrite(pins_.csn, HIGH);
  spi_.endTransaction();
}

void Nrf905::startReceive() {
  setStandby();
  digitalWrite(pins_.txen, LOW);
  digitalWrite(pins_.ce, HIGH);
  delayMicroseconds(kModeSwitchUs);
}

void Nrf905::setStandby() {
  digitalWrite(pins_.ce, LOW);
}

void Nrf905::writeConfig() {
  spi_.beginTransaction(SPISettings(spi_hz_, MSBFIRST, SPI_MODE0));
  digitalWrite(pins_.csn, LOW);
  spi_.transfer(kWriteConfig);
  for (size_t i = 0; i < 10; ++i) {
    spi_.transfer(config_.registers[i]);
  }
  digitalWrite(pins_.csn, HIGH);
  spi_.endTransaction();
}

void Nrf905::writePayload(const uint8_t* frame, size_t length) {
  uint8_t padded[kPayloadWidth] = {0};
  memcpy(padded, frame, length);

  spi_.beginTransaction(SPISettings(spi_hz_, MSBFIRST, SPI_MODE0));
  digitalWrite(pins_.csn, LOW);
  spi_.transfer(kWriteTxPayload);
  for (size_t i = 0; i < kPayloadWidth; ++i) {
    spi_.transfer(padded[i]);
  }
  digitalWrite(pins_.csn, HIGH);
  spi_.endTransaction();
}

void Nrf905::writeTxAddress() {
  spi_.beginTransaction(SPISettings(spi_hz_, MSBFIRST, SPI_MODE0));
  digitalWrite(pins_.csn, LOW);
  spi_.transfer(kWriteTxAddress);
  for (size_t i = 0; i < 4; ++i) {
    spi_.transfer(config_.registers[5 + i]);
  }
  digitalWrite(pins_.csn, HIGH);
  spi_.endTransaction();
}
