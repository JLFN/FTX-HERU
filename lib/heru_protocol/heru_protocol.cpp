#include "heru_protocol.h"

namespace heru {
namespace {

// Complete frames, including the trailing vendor checksum, captured from the
// original remote. Do not edit these without a new capture: the checksum is
// not generatable from the rest of the frame.
const uint8_t kPollStatusAFrame[] = {
    0x0B, 0xCC, 0x64, 0x4A, 0xB0, 0x04, 0xD9, 0xA9, 0x01, 0x9A, 0x86, 0x58};
const uint8_t kPollStatusBFrame[] = {
    0x0B, 0xCC, 0x64, 0x4A, 0xB0, 0x04, 0xD9, 0xA9, 0x01, 0x9B, 0x96, 0x79};
const uint8_t kAwayOnFrame[] = {
    0x0C, 0xCC, 0x64, 0x4A, 0xB0, 0x04, 0xD9, 0xA9,
    0x02, 0x41, 0x01, 0x29, 0xE2};
const uint8_t kAwayOffFrame[] = {
    0x0C, 0xCC, 0x64, 0x4A, 0xB0, 0x04, 0xD9, 0xA9,
    0x02, 0x41, 0x00, 0x39, 0xC3};
const uint8_t kForceOnFrame[] = {
    0x0C, 0xCC, 0x64, 0x4A, 0xB0, 0x04, 0xD9, 0xA9,
    0x02, 0x40, 0x01, 0x1A, 0xD3};
const uint8_t kForceOffFrame[] = {
    0x0C, 0xCC, 0x64, 0x4A, 0xB0, 0x04, 0xD9, 0xA9,
    0x02, 0x40, 0x00, 0x0A, 0xF2};

constexpr uint16_t readBe16(const uint8_t* bytes) {
  return static_cast<uint16_t>((static_cast<uint16_t>(bytes[0]) << 8) | bytes[1]);
}

constexpr int16_t readBeI16(const uint8_t* bytes) {
  return static_cast<int16_t>(readBe16(bytes));
}

}  // namespace

const uint8_t kUnitAddress[kDestinationLength] = {0xCC, 0x64, 0x4A, 0xB0};
const uint8_t kRemoteAddress[kSourceLength] = {0x04, 0xD9, 0xA9};

const uint8_t* commandBytes(Command command) {
  switch (command) {
    case Command::PollStatusA:
      return kPollStatusAFrame;
    case Command::PollStatusB:
      return kPollStatusBFrame;
    case Command::AwayOn:
      return kAwayOnFrame;
    case Command::AwayOff:
      return kAwayOffFrame;
    case Command::ForceOn:
      return kForceOnFrame;
    case Command::ForceOff:
      return kForceOffFrame;
  }
  return nullptr;
}

size_t commandSize(Command command) {
  switch (command) {
    case Command::PollStatusA:
      return sizeof(kPollStatusAFrame);
    case Command::PollStatusB:
      return sizeof(kPollStatusBFrame);
    case Command::AwayOn:
      return sizeof(kAwayOnFrame);
    case Command::AwayOff:
      return sizeof(kAwayOffFrame);
    case Command::ForceOn:
      return sizeof(kForceOnFrame);
    case Command::ForceOff:
      return sizeof(kForceOffFrame);
  }
  return 0;
}

uint16_t commandWireId(Command command) {
  switch (command) {
    case Command::PollStatusA:
      return kCmdRequestStatusA;
    case Command::PollStatusB:
      return kCmdRequestStatusB;
    case Command::AwayOn:
      return kCmdAwayOn;
    case Command::AwayOff:
      return kCmdAwayOff;
    case Command::ForceOn:
      return kCmdForceOn;
    case Command::ForceOff:
      return kCmdForceOff;
  }
  return 0;
}

const char* commandName(Command command) {
  switch (command) {
    case Command::PollStatusA:
      return "poll status A";
    case Command::PollStatusB:
      return "poll status B";
    case Command::AwayOn:
      return "away on";
    case Command::AwayOff:
      return "away off";
    case Command::ForceOn:
      return "force on";
    case Command::ForceOff:
      return "force off";
  }
  return "unknown";
}

size_t frameSize(const uint8_t* buffer, size_t available) {
  if (buffer == nullptr || available == 0) {
    return 0;
  }
  const size_t total = static_cast<size_t>(buffer[kOffsetLength]) + 1;
  if (total < kMinFrameLength || total > kMaxFrameLength || total > available) {
    return 0;
  }
  return total;
}

bool frameCommand(const uint8_t* buffer, size_t length, uint16_t& command) {
  if (buffer == nullptr || length < kOffsetPayload) {
    return false;
  }
  command = readBe16(buffer + kOffsetCommand);
  return true;
}

bool frameAddressesMatch(const uint8_t* buffer, size_t length) {
  if (buffer == nullptr || length < kOffsetPayload) {
    return false;
  }
  for (size_t i = 0; i < kDestinationLength; ++i) {
    if (buffer[kOffsetDestination + i] != kUnitAddress[i]) {
      return false;
    }
  }
  for (size_t i = 0; i < kSourceLength; ++i) {
    if (buffer[kOffsetSource + i] != kRemoteAddress[i]) {
      return false;
    }
  }
  return true;
}

bool decodeTemperatures(const uint8_t* buffer, size_t length,
                        Temperatures& out) {
  const size_t total = frameSize(buffer, length);
  uint16_t command = 0;
  if (total == 0 || total < 18 || !frameCommand(buffer, total, command) ||
      command != kCmdResponseTemperatures) {
    return false;
  }

  out.outdoor_air_dc = readBeI16(buffer + 10);
  out.extract_air_dc = readBeI16(buffer + 12);
  out.supply_air_dc = readBeI16(buffer + 14);
  out.exhaust_air_dc = readBeI16(buffer + 16);
  return true;
}

bool decodeStatus(const uint8_t* buffer, size_t length, Status& out) {
  const size_t total = frameSize(buffer, length);
  uint16_t command = 0;
  if (total == 0 || total < 30 || !frameCommand(buffer, total, command) ||
      command != kCmdResponseStatus) {
    return false;
  }

  out.force = buffer[17] != 0;
  out.away = buffer[19] != 0;
  out.supply_fan_rpm = readBe16(buffer + 26);
  out.extract_fan_rpm = readBe16(buffer + 28);
  return true;
}

}  // namespace heru
