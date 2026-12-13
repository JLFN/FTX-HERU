// Host tests for the HERU frame parser. Run with: pio test -e native

#include <string.h>
#include <unity.h>

#include <initializer_list>

#include "heru_protocol.h"

namespace {

constexpr uint8_t kExpectedPollA[] = {0x0B, 0xCC, 0x64, 0x4A, 0xB0, 0x04,
                                      0xD9, 0xA9, 0x01, 0x9A, 0x86, 0x58};
constexpr uint8_t kExpectedPollB[] = {0x0B, 0xCC, 0x64, 0x4A, 0xB0, 0x04,
                                      0xD9, 0xA9, 0x01, 0x9B, 0x96, 0x79};
constexpr uint8_t kExpectedAwayOn[] = {0x0C, 0xCC, 0x64, 0x4A, 0xB0, 0x04,
                                       0xD9, 0xA9, 0x02, 0x41, 0x01, 0x29,
                                       0xE2};
constexpr uint8_t kExpectedAwayOff[] = {0x0C, 0xCC, 0x64, 0x4A, 0xB0, 0x04,
                                        0xD9, 0xA9, 0x02, 0x41, 0x00, 0x39,
                                        0xC3};
constexpr uint8_t kExpectedForceOn[] = {0x0C, 0xCC, 0x64, 0x4A, 0xB0, 0x04,
                                        0xD9, 0xA9, 0x02, 0x40, 0x01, 0x1A,
                                        0xD3};
constexpr uint8_t kExpectedForceOff[] = {0x0C, 0xCC, 0x64, 0x4A, 0xB0, 0x04,
                                         0xD9, 0xA9, 0x02, 0x40, 0x00, 0x0A,
                                         0xF2};

void putBe16(uint8_t* bytes, uint16_t value) {
  bytes[0] = static_cast<uint8_t>(value >> 8);
  bytes[1] = static_cast<uint8_t>(value & 0xFF);
}

void putBeI16(uint8_t* bytes, int16_t value) {
  putBe16(bytes, static_cast<uint16_t>(value));
}

void assertFrameEquals(const uint8_t* expected, size_t expectedSize,
                       heru::Command command) {
  TEST_ASSERT_EQUAL_UINT(expectedSize, heru::commandSize(command));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, heru::commandBytes(command),
                                expectedSize);
  TEST_ASSERT_EQUAL_UINT8(expectedSize - 1,
                          heru::commandBytes(command)[heru::kOffsetLength]);
}

// Builds a response frame with the captured addresses and the requested
// command number. The payload bytes are filled by the caller.
size_t buildFrame(uint8_t* frame, uint16_t command, size_t totalLength) {
  memset(frame, 0, heru::kMaxFrameLength);
  frame[heru::kOffsetLength] = static_cast<uint8_t>(totalLength - 1);
  memcpy(frame + heru::kOffsetDestination, heru::kUnitAddress,
         heru::kDestinationLength);
  memcpy(frame + heru::kOffsetSource, heru::kRemoteAddress,
         heru::kSourceLength);
  putBe16(frame + heru::kOffsetCommand, command);
  return totalLength;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_captured_frames_are_byte_exact() {
  assertFrameEquals(kExpectedPollA, sizeof(kExpectedPollA),
                    heru::Command::PollStatusA);
  assertFrameEquals(kExpectedPollB, sizeof(kExpectedPollB),
                    heru::Command::PollStatusB);
  assertFrameEquals(kExpectedAwayOn, sizeof(kExpectedAwayOn),
                    heru::Command::AwayOn);
  assertFrameEquals(kExpectedAwayOff, sizeof(kExpectedAwayOff),
                    heru::Command::AwayOff);
  assertFrameEquals(kExpectedForceOn, sizeof(kExpectedForceOn),
                    heru::Command::ForceOn);
  assertFrameEquals(kExpectedForceOff, sizeof(kExpectedForceOff),
                    heru::Command::ForceOff);
}

void test_captured_frames_carry_expected_command_numbers() {
  for (heru::Command command :
       {heru::Command::PollStatusA, heru::Command::PollStatusB,
        heru::Command::AwayOn, heru::Command::AwayOff, heru::Command::ForceOn,
        heru::Command::ForceOff}) {
    const uint8_t* bytes = heru::commandBytes(command);
    const size_t size = heru::commandSize(command);
    uint16_t parsed = 0;
    TEST_ASSERT_TRUE(heru::frameCommand(bytes, size, parsed));
    TEST_ASSERT_EQUAL_HEX16(heru::commandWireId(command), parsed);
    TEST_ASSERT_TRUE(heru::frameAddressesMatch(bytes, size));
    TEST_ASSERT_EQUAL_UINT(size, heru::frameSize(bytes, size));
  }
}

void test_frame_size_requires_the_whole_frame() {
  const uint8_t* poll = heru::commandBytes(heru::Command::PollStatusA);
  const size_t size = heru::commandSize(heru::Command::PollStatusA);
  TEST_ASSERT_EQUAL_UINT(size, heru::frameSize(poll, size));
  TEST_ASSERT_EQUAL_UINT(0, heru::frameSize(poll, size - 1));
  TEST_ASSERT_EQUAL_UINT(0, heru::frameSize(poll, 0));
  TEST_ASSERT_EQUAL_UINT(0, heru::frameSize(nullptr, size));

  uint8_t oversized[33] = {0};
  oversized[0] = 32;  // total would be 33, above the payload width
  TEST_ASSERT_EQUAL_UINT(0, heru::frameSize(oversized, sizeof(oversized)));
}

void test_decode_temperatures_uses_signed_tenths() {
  // Synthetic frame: the field offsets are the ones recovered from the
  // original logger, so this test pins byte order and signedness.
  uint8_t frame[heru::kMaxFrameLength];
  const size_t size = buildFrame(frame, heru::kCmdResponseTemperatures, 22);
  putBeI16(frame + 10, 123);    // 12.3 C outdoor air
  putBeI16(frame + 12, -45);    // -4.5 C extract air
  putBeI16(frame + 14, 201);    // 20.1 C supply air
  putBeI16(frame + 16, -101);   // -10.1 C exhaust air

  heru::Temperatures temperatures{};
  TEST_ASSERT_TRUE(heru::decodeTemperatures(frame, size, temperatures));
  TEST_ASSERT_EQUAL_INT16(123, temperatures.outdoor_air_dc);
  TEST_ASSERT_EQUAL_INT16(-45, temperatures.extract_air_dc);
  TEST_ASSERT_EQUAL_INT16(201, temperatures.supply_air_dc);
  TEST_ASSERT_EQUAL_INT16(-101, temperatures.exhaust_air_dc);
}

void test_decode_temperatures_rejects_other_commands_and_short_frames() {
  uint8_t frame[heru::kMaxFrameLength];
  size_t size = buildFrame(frame, heru::kCmdResponseStatus, 22);
  heru::Temperatures temperatures{};
  TEST_ASSERT_FALSE(heru::decodeTemperatures(frame, size, temperatures));

  size = buildFrame(frame, heru::kCmdResponseTemperatures, 17);
  TEST_ASSERT_FALSE(heru::decodeTemperatures(frame, size, temperatures));
}

void test_decode_status_fields() {
  uint8_t frame[heru::kMaxFrameLength];
  const size_t size = buildFrame(frame, heru::kCmdResponseStatus, 30);
  frame[17] = 1;  // boost
  frame[19] = 1;  // away
  putBe16(frame + 26, 250);  // supply fan
  putBe16(frame + 28, 180);  // extract fan

  heru::Status status{};
  TEST_ASSERT_TRUE(heru::decodeStatus(frame, size, status));
  TEST_ASSERT_TRUE(status.force);
  TEST_ASSERT_TRUE(status.away);
  TEST_ASSERT_EQUAL_UINT16(250, status.supply_fan_rpm);
  TEST_ASSERT_EQUAL_UINT16(180, status.extract_fan_rpm);
}

void test_decode_status_rejects_short_frames() {
  uint8_t frame[heru::kMaxFrameLength];
  const size_t size = buildFrame(frame, heru::kCmdResponseStatus, 29);
  heru::Status status{};
  TEST_ASSERT_FALSE(heru::decodeStatus(frame, size, status));
}

void test_addresses_must_match_capture() {
  uint8_t frame[heru::kMaxFrameLength];
  const size_t size = buildFrame(frame, heru::kCmdResponseStatus, 30);
  TEST_ASSERT_TRUE(heru::frameAddressesMatch(frame, size));
  frame[1] ^= 0xFF;
  TEST_ASSERT_FALSE(heru::frameAddressesMatch(frame, size));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_captured_frames_are_byte_exact);
  RUN_TEST(test_captured_frames_carry_expected_command_numbers);
  RUN_TEST(test_frame_size_requires_the_whole_frame);
  RUN_TEST(test_decode_temperatures_uses_signed_tenths);
  RUN_TEST(test_decode_temperatures_rejects_other_commands_and_short_frames);
  RUN_TEST(test_decode_status_fields);
  RUN_TEST(test_decode_status_rejects_short_frames);
  RUN_TEST(test_addresses_must_match_capture);
  return UNITY_END();
}
