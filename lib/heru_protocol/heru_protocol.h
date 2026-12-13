// HERU FTX radio protocol, reverse engineered from the traffic captured with
// HERU_radio_logger. See docs/protocol.md for the frame table and evidence.
//
// This library is deliberately free of Arduino dependencies so the host test
// suite can exercise it on a workstation.

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace heru {

// The nRF905 payload width configured by the captured radio settings
// (register bytes 3 and 4 are 0x20 0x20, i.e. 32 bytes).
constexpr size_t kMaxFrameLength = 32;

// Frame layout, offsets in bytes from the first payload byte:
//
//   0        length (number of bytes that follow, excluding this byte)
//   1..4     destination application address
//   5..7     source application address
//   8..9     command, big endian
//   10..n-3  command payload
//   n-2..n-1 checksum (vendor specific, replayed, never recomputed)
//
// The four byte addresses below were captured from the original remote and
// the ventilation unit. The remote has address 04 D9 A9 and the unit has
// address CC 64 4A B0.
constexpr size_t kOffsetLength = 0;
constexpr size_t kOffsetDestination = 1;
constexpr size_t kOffsetSource = 5;
constexpr size_t kOffsetCommand = 8;
constexpr size_t kOffsetPayload = 10;
constexpr size_t kChecksumLength = 2;
constexpr size_t kMinFrameLength = kOffsetPayload + kChecksumLength;

constexpr size_t kDestinationLength = 4;
constexpr size_t kSourceLength = 3;

extern const uint8_t kUnitAddress[kDestinationLength];  // CC 64 4A B0
extern const uint8_t kRemoteAddress[kSourceLength];     // 04 D9 A9

// Command numbers as they appear in the frame header.
constexpr uint16_t kCmdRequestStatusA = 0x019A;
constexpr uint16_t kCmdRequestStatusB = 0x019B;
constexpr uint16_t kCmdAwayOn = 0x0241;
constexpr uint16_t kCmdAwayOff = 0x0241;  // same command, payload byte differs
constexpr uint16_t kCmdForceOn = 0x0240;
constexpr uint16_t kCmdForceOff = 0x0240;
constexpr uint16_t kCmdResponseTemperatures = 0x159B;
constexpr uint16_t kCmdResponseStatus = 0x159A;

// The six complete frames captured from the remote. The trailing two bytes
// are a vendor checksum that could not be reproduced by any standard CRC16
// variant, so frames are replayed verbatim instead of being rebuilt.
enum class Command : uint8_t {
  PollStatusA,
  PollStatusB,
  AwayOn,
  AwayOff,
  ForceOn,
  ForceOff,
};

const uint8_t* commandBytes(Command command);
size_t commandSize(Command command);
uint16_t commandWireId(Command command);
const char* commandName(Command command);

// Returns the total frame length when the buffer holds a complete frame with
// a plausible length byte, or 0 when it does not.
size_t frameSize(const uint8_t* buffer, size_t available);

// Reads the command number from a frame. Returns false when the frame is too
// short to contain one.
bool frameCommand(const uint8_t* buffer, size_t length, uint16_t& command);

// True when the application addresses match the captured unit and remote.
bool frameAddressesMatch(const uint8_t* buffer, size_t length);

// Decoded 0x159B response. Values are tenths of a degree Celsius and signed:
// the unit reports outdoor temperatures below zero as negative int16 values.
struct Temperatures {
  int16_t outdoor_air_dc;  // uteluft in, frame bytes 10..11
  int16_t extract_air_dc;  // franluft hus, frame bytes 12..13
  int16_t supply_air_dc;   // tilluft hus, frame bytes 14..15
  int16_t exhaust_air_dc;  // avluft ut, frame bytes 16..17
};

// Decoded 0x159A response.
struct Status {
  bool force;              // forcering, frame byte 17
  bool away;               // bortalage, frame byte 19
  uint16_t supply_fan_rpm; // tilluftsflakt, frame bytes 26..27
  uint16_t extract_fan_rpm;// franluftsflakt, frame bytes 28..29
};

bool decodeTemperatures(const uint8_t* buffer, size_t length, Temperatures& out);
bool decodeStatus(const uint8_t* buffer, size_t length, Status& out);

}  // namespace heru
