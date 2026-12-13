// Host tests for the Modbus TCP core. Run with: pio test -e native

#include <string.h>
#include <unity.h>

#include "modbus_tcp.h"

namespace {

class FakeRegisters : public modbus::RegisterMap {
 public:
  uint16_t values[32] = {0};
  bool writable[32] = {false};
  int writeCount = 0;

  FakeRegisters() {
    writable[10] = true;
    writable[11] = true;
  }

  uint16_t holdingCount() const override { return 32; }
  uint16_t readHolding(uint16_t address) const override {
    return values[address];
  }
  bool isHoldingWritable(uint16_t address) const override {
    return writable[address];
  }
  bool writeHolding(uint16_t address, uint16_t value) override {
    if (!writable[address]) {
      return false;
    }
    values[address] = value;
    ++writeCount;
    return true;
  }
};

size_t buildRead(uint8_t* buffer, uint16_t start, uint16_t quantity) {
  buffer[0] = 0x00;
  buffer[1] = 0x01;
  buffer[2] = 0x00;
  buffer[3] = 0x00;
  buffer[4] = 0x00;
  buffer[5] = 0x06;
  buffer[6] = 0x01;
  buffer[7] = 0x03;
  buffer[8] = static_cast<uint8_t>(start >> 8);
  buffer[9] = static_cast<uint8_t>(start & 0xFF);
  buffer[10] = static_cast<uint8_t>(quantity >> 8);
  buffer[11] = static_cast<uint8_t>(quantity & 0xFF);
  return 12;
}

size_t buildWriteSingle(uint8_t* buffer, uint16_t address, uint16_t value) {
  buffer[0] = 0x00;
  buffer[1] = 0x02;
  buffer[2] = 0x00;
  buffer[3] = 0x00;
  buffer[4] = 0x00;
  buffer[5] = 0x06;
  buffer[6] = 0x01;
  buffer[7] = 0x06;
  buffer[8] = static_cast<uint8_t>(address >> 8);
  buffer[9] = static_cast<uint8_t>(address & 0xFF);
  buffer[10] = static_cast<uint8_t>(value >> 8);
  buffer[11] = static_cast<uint8_t>(value & 0xFF);
  return 12;
}

size_t buildWriteMultiple(uint8_t* buffer, uint16_t start, uint16_t quantity,
                          const uint16_t* values, int byteCountOverride = -1) {
  const uint8_t byteCount =
      byteCountOverride >= 0 ? static_cast<uint8_t>(byteCountOverride)
                             : static_cast<uint8_t>(quantity * 2);
  buffer[0] = 0x00;
  buffer[1] = 0x03;
  buffer[2] = 0x00;
  buffer[3] = 0x00;
  buffer[4] = 0x00;
  buffer[5] = static_cast<uint8_t>(7 + byteCount);
  buffer[6] = 0x01;
  buffer[7] = 0x10;
  buffer[8] = static_cast<uint8_t>(start >> 8);
  buffer[9] = static_cast<uint8_t>(start & 0xFF);
  buffer[10] = static_cast<uint8_t>(quantity >> 8);
  buffer[11] = static_cast<uint8_t>(quantity & 0xFF);
  buffer[12] = byteCount;
  for (uint16_t i = 0; i < quantity; ++i) {
    buffer[13 + i * 2] = static_cast<uint8_t>(values[i] >> 8);
    buffer[14 + i * 2] = static_cast<uint8_t>(values[i] & 0xFF);
  }
  return 13 + static_cast<size_t>(byteCount);
}

void assertException(const uint8_t* response, size_t length,
                     uint8_t functionCode, uint8_t exceptionCode) {
  TEST_ASSERT_EQUAL_UINT(9, length);
  TEST_ASSERT_EQUAL_HEX8(0x00, response[2]);
  TEST_ASSERT_EQUAL_HEX8(0x00, response[3]);
  TEST_ASSERT_EQUAL_HEX8(0x00, response[4]);
  TEST_ASSERT_EQUAL_HEX8(0x03, response[5]);
  TEST_ASSERT_EQUAL_HEX8(functionCode | 0x80, response[7]);
  TEST_ASSERT_EQUAL_HEX8(exceptionCode, response[8]);
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_read_holding_registers() {
  FakeRegisters registers;
  registers.values[0] = 0x1234;
  registers.values[1] = 0xFFFE;
  uint8_t request[260];
  uint8_t response[260];
  const size_t requestLength = buildRead(request, 0, 2);

  const size_t length =
      modbus::process(request, requestLength, registers, response,
                      sizeof(response));
  TEST_ASSERT_EQUAL_UINT(13, length);
  TEST_ASSERT_EQUAL_HEX8(0x00, response[0]);
  TEST_ASSERT_EQUAL_HEX8(0x01, response[1]);
  TEST_ASSERT_EQUAL_HEX8(0x00, response[2]);
  TEST_ASSERT_EQUAL_HEX8(0x00, response[3]);
  TEST_ASSERT_EQUAL_HEX8(0x00, response[4]);
  TEST_ASSERT_EQUAL_HEX8(0x07, response[5]);
  TEST_ASSERT_EQUAL_HEX8(0x01, response[6]);
  TEST_ASSERT_EQUAL_HEX8(0x03, response[7]);
  TEST_ASSERT_EQUAL_HEX8(0x04, response[8]);
  TEST_ASSERT_EQUAL_HEX8(0x12, response[9]);
  TEST_ASSERT_EQUAL_HEX8(0x34, response[10]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, response[11]);
  TEST_ASSERT_EQUAL_HEX8(0xFE, response[12]);
}

void test_read_zero_quantity_is_illegal_value() {
  FakeRegisters registers;
  uint8_t request[260];
  uint8_t response[260];
  const size_t requestLength = buildRead(request, 0, 0);
  const size_t length =
      modbus::process(request, requestLength, registers, response,
                      sizeof(response));
  assertException(response, length, 0x03, 3);
}

void test_read_out_of_range_is_illegal_address() {
  FakeRegisters registers;
  uint8_t request[260];
  uint8_t response[260];
  const size_t requestLength = buildRead(request, 31, 2);
  const size_t length =
      modbus::process(request, requestLength, registers, response,
                      sizeof(response));
  assertException(response, length, 0x03, 2);
}

void test_write_single_register_echoes_and_stores() {
  FakeRegisters registers;
  uint8_t request[260];
  uint8_t response[260];
  const size_t requestLength = buildWriteSingle(request, 10, 1);

  const size_t length =
      modbus::process(request, requestLength, registers, response,
                      sizeof(response));
  TEST_ASSERT_EQUAL_UINT(12, length);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(request, response, 12);
  TEST_ASSERT_EQUAL_UINT16(1, registers.values[10]);
  TEST_ASSERT_EQUAL_INT(1, registers.writeCount);
}

void test_write_single_read_only_is_illegal_address() {
  FakeRegisters registers;
  uint8_t request[260];
  uint8_t response[260];
  const size_t requestLength = buildWriteSingle(request, 0, 1);

  const size_t length =
      modbus::process(request, requestLength, registers, response,
                      sizeof(response));
  assertException(response, length, 0x06, 2);
  TEST_ASSERT_EQUAL_INT(0, registers.writeCount);
}

void test_write_multiple_registers() {
  FakeRegisters registers;
  const uint16_t values[] = {1, 0};
  uint8_t request[260];
  uint8_t response[260];
  const size_t requestLength = buildWriteMultiple(request, 10, 2, values);

  const size_t length =
      modbus::process(request, requestLength, registers, response,
                      sizeof(response));
  TEST_ASSERT_EQUAL_UINT(12, length);
  TEST_ASSERT_EQUAL_HEX8(0x10, response[7]);
  TEST_ASSERT_EQUAL_HEX8(0x00, response[8]);
  TEST_ASSERT_EQUAL_HEX8(0x0A, response[9]);
  TEST_ASSERT_EQUAL_HEX8(0x00, response[10]);
  TEST_ASSERT_EQUAL_HEX8(0x02, response[11]);
  TEST_ASSERT_EQUAL_UINT16(1, registers.values[10]);
  TEST_ASSERT_EQUAL_UINT16(0, registers.values[11]);
}

void test_write_multiple_validates_whole_range_before_writing() {
  FakeRegisters registers;
  registers.values[10] = 0xABCD;
  const uint16_t values[] = {1, 0};
  uint8_t request[260];
  uint8_t response[260];
  // Address 9 is read-only, address 10 is writable: the request must be
  // rejected without touching address 10.
  const size_t requestLength = buildWriteMultiple(request, 9, 2, values);

  const size_t length =
      modbus::process(request, requestLength, registers, response,
                      sizeof(response));
  assertException(response, length, 0x10, 2);
  TEST_ASSERT_EQUAL_INT(0, registers.writeCount);
  TEST_ASSERT_EQUAL_UINT16(0xABCD, registers.values[10]);
}

void test_write_multiple_byte_count_mismatch() {
  FakeRegisters registers;
  const uint16_t values[] = {1, 0};
  uint8_t request[260];
  uint8_t response[260];
  const size_t requestLength =
      buildWriteMultiple(request, 10, 2, values, 2);

  const size_t length =
      modbus::process(request, requestLength, registers, response,
                      sizeof(response));
  assertException(response, length, 0x10, 3);
  TEST_ASSERT_EQUAL_INT(0, registers.writeCount);
}

void test_unsupported_function_is_illegal_function() {
  FakeRegisters registers;
  uint8_t request[260];
  uint8_t response[260];
  const size_t requestLength = buildRead(request, 0, 1);
  request[7] = 0x04;

  const size_t length =
      modbus::process(request, requestLength, registers, response,
                      sizeof(response));
  assertException(response, length, 0x04, 1);
}

void test_invalid_protocol_id_is_ignored() {
  FakeRegisters registers;
  uint8_t request[260];
  uint8_t response[260];
  const size_t requestLength = buildRead(request, 0, 1);
  request[3] = 0x01;

  TEST_ASSERT_EQUAL_UINT(
      0, modbus::process(request, requestLength, registers, response,
                         sizeof(response)));
}

void test_length_mismatch_is_ignored() {
  FakeRegisters registers;
  uint8_t request[260];
  uint8_t response[260];
  const size_t requestLength = buildRead(request, 0, 1);
  request[5] = 0x05;

  TEST_ASSERT_EQUAL_UINT(
      0, modbus::process(request, requestLength, registers, response,
                         sizeof(response)));
}

void test_small_response_buffer_is_rejected() {
  FakeRegisters registers;
  uint8_t request[260];
  uint8_t response[8];
  const size_t requestLength = buildRead(request, 0, 2);

  TEST_ASSERT_EQUAL_UINT(
      0, modbus::process(request, requestLength, registers, response,
                         sizeof(response)));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_read_holding_registers);
  RUN_TEST(test_read_zero_quantity_is_illegal_value);
  RUN_TEST(test_read_out_of_range_is_illegal_address);
  RUN_TEST(test_write_single_register_echoes_and_stores);
  RUN_TEST(test_write_single_read_only_is_illegal_address);
  RUN_TEST(test_write_multiple_registers);
  RUN_TEST(test_write_multiple_validates_whole_range_before_writing);
  RUN_TEST(test_write_multiple_byte_count_mismatch);
  RUN_TEST(test_unsupported_function_is_illegal_function);
  RUN_TEST(test_invalid_protocol_id_is_ignored);
  RUN_TEST(test_length_mismatch_is_ignored);
  RUN_TEST(test_small_response_buffer_is_rejected);
  return UNITY_END();
}
