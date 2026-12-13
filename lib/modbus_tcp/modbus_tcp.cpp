#include "modbus_tcp.h"

#include <string.h>

namespace modbus {
namespace {

constexpr size_t kMbapLength = 7;  // transaction, protocol, length, unit
constexpr uint8_t kReadHoldingRegisters = 3;
constexpr uint8_t kWriteSingleRegister = 6;
constexpr uint8_t kWriteMultipleRegisters = 16;
constexpr uint8_t kExceptionFlag = 0x80;

constexpr uint16_t readBe16(const uint8_t* bytes) {
  return static_cast<uint16_t>((static_cast<uint16_t>(bytes[0]) << 8) | bytes[1]);
}

constexpr void writeBe16(uint8_t* bytes, uint16_t value) {
  bytes[0] = static_cast<uint8_t>(value >> 8);
  bytes[1] = static_cast<uint8_t>(value & 0xFF);
}

// Copies the MBAP header and returns the offset of the PDU. pduLength counts
// the function code and all following bytes.
size_t beginResponse(const uint8_t* request, uint8_t* response,
                     size_t responseCapacity, size_t pduLength) {
  if (responseCapacity < kMbapLength + pduLength) {
    return 0;
  }
  response[0] = request[0];
  response[1] = request[1];
  response[2] = 0;
  response[3] = 0;
  const uint16_t mbapLength = static_cast<uint16_t>(1 + pduLength);
  writeBe16(response + 4, mbapLength);
  response[6] = request[6];
  return kMbapLength;
}

size_t exceptionResponse(const uint8_t* request, uint8_t* response,
                         size_t responseCapacity, Exception code) {
  const size_t offset =
      beginResponse(request, response, responseCapacity, 2);
  if (offset == 0) {
    return 0;
  }
  response[offset] = request[7] | kExceptionFlag;
  response[offset + 1] = static_cast<uint8_t>(code);
  return offset + 2;
}

size_t handleReadHolding(const uint8_t* request, size_t requestLength,
                         RegisterMap& registers, uint8_t* response,
                         size_t responseCapacity) {
  if (requestLength != 12) {
    return exceptionResponse(request, response, responseCapacity,
                             Exception::IllegalDataValue);
  }
  const uint16_t start = readBe16(request + 8);
  const uint16_t quantity = readBe16(request + 10);
  if (quantity == 0 || quantity > 125) {
    return exceptionResponse(request, response, responseCapacity,
                             Exception::IllegalDataValue);
  }
  if (static_cast<uint32_t>(start) + quantity > registers.holdingCount()) {
    return exceptionResponse(request, response, responseCapacity,
                             Exception::IllegalDataAddress);
  }

  const size_t offset =
      beginResponse(request, response, responseCapacity, 2 + 2u * quantity);
  if (offset == 0) {
    return 0;
  }
  response[offset] = kReadHoldingRegisters;
  response[offset + 1] = static_cast<uint8_t>(quantity * 2);
  size_t cursor = offset + 2;
  for (uint16_t i = 0; i < quantity; ++i) {
    writeBe16(response + cursor, registers.readHolding(start + i));
    cursor += 2;
  }
  return cursor;
}

size_t handleWriteSingle(const uint8_t* request, size_t requestLength,
                         RegisterMap& registers, uint8_t* response,
                         size_t responseCapacity) {
  if (requestLength != 12) {
    return exceptionResponse(request, response, responseCapacity,
                             Exception::IllegalDataValue);
  }
  const uint16_t address = readBe16(request + 8);
  const uint16_t value = readBe16(request + 10);
  if (address >= registers.holdingCount() ||
      !registers.isHoldingWritable(address)) {
    return exceptionResponse(request, response, responseCapacity,
                             Exception::IllegalDataAddress);
  }
  if (!registers.writeHolding(address, value)) {
    return exceptionResponse(request, response, responseCapacity,
                             Exception::ServerDeviceFailure);
  }
  if (responseCapacity < 12) {
    return 0;
  }
  // A successful write echoes the request.
  memcpy(response, request, 12);
  return 12;
}

size_t handleWriteMultiple(const uint8_t* request, size_t requestLength,
                           RegisterMap& registers, uint8_t* response,
                           size_t responseCapacity) {
  if (requestLength < 13) {
    return exceptionResponse(request, response, responseCapacity,
                             Exception::IllegalDataValue);
  }
  const uint16_t start = readBe16(request + 8);
  const uint16_t quantity = readBe16(request + 10);
  const uint8_t byteCount = request[12];
  if (quantity == 0 || quantity > 123) {
    return exceptionResponse(request, response, responseCapacity,
                             Exception::IllegalDataValue);
  }
  if (byteCount != quantity * 2 ||
      requestLength != 13u + static_cast<size_t>(byteCount)) {
    return exceptionResponse(request, response, responseCapacity,
                             Exception::IllegalDataValue);
  }
  if (static_cast<uint32_t>(start) + quantity > registers.holdingCount()) {
    return exceptionResponse(request, response, responseCapacity,
                             Exception::IllegalDataAddress);
  }
  // Validate the whole range before writing anything, so a rejected request
  // never leaves a partial update behind.
  for (uint16_t i = 0; i < quantity; ++i) {
    if (!registers.isHoldingWritable(start + i)) {
      return exceptionResponse(request, response, responseCapacity,
                               Exception::IllegalDataAddress);
    }
  }
  for (uint16_t i = 0; i < quantity; ++i) {
    const uint16_t value = readBe16(request + 13 + 2u * i);
    if (!registers.writeHolding(start + i, value)) {
      return exceptionResponse(request, response, responseCapacity,
                               Exception::ServerDeviceFailure);
    }
  }

  const size_t offset = beginResponse(request, response, responseCapacity, 5);
  if (offset == 0) {
    return 0;
  }
  response[offset] = kWriteMultipleRegisters;
  writeBe16(response + offset + 1, start);
  writeBe16(response + offset + 3, quantity);
  return offset + 5;
}

}  // namespace

size_t process(const uint8_t* request, size_t requestLength,
               RegisterMap& registers, uint8_t* response,
               size_t responseCapacity) {
  if (request == nullptr || response == nullptr ||
      requestLength < kMbapLength + 1 || requestLength > kMaxAduLength) {
    return 0;
  }
  // Only Modbus is supported on this port.
  if (request[2] != 0 || request[3] != 0) {
    return 0;
  }
  const uint16_t mbapLength = readBe16(request + 4);
  if (mbapLength < 2 || mbapLength > kMaxPduLength + 1 ||
      static_cast<size_t>(mbapLength) + 6 != requestLength) {
    return 0;
  }

  switch (request[7]) {
    case kReadHoldingRegisters:
      return handleReadHolding(request, requestLength, registers, response,
                               responseCapacity);
    case kWriteSingleRegister:
      return handleWriteSingle(request, requestLength, registers, response,
                               responseCapacity);
    case kWriteMultipleRegisters:
      return handleWriteMultiple(request, requestLength, registers, response,
                                 responseCapacity);
    default:
      return exceptionResponse(request, response, responseCapacity,
                               Exception::IllegalFunction);
  }
}

}  // namespace modbus
