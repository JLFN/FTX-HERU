// Small, transport-free Modbus TCP server core.
//
// Only the three function codes the HERU bridge needs are implemented:
// 03 read holding registers, 06 write single register and 16 write multiple
// registers. The code is free of Arduino dependencies so it can be tested on
// a workstation.

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace modbus {

constexpr size_t kMaxAduLength = 260;
constexpr size_t kMaxPduLength = 253;

enum class Exception : uint8_t {
  IllegalFunction = 1,
  IllegalDataAddress = 2,
  IllegalDataValue = 3,
  ServerDeviceFailure = 4,
};

class RegisterMap {
 public:
  virtual ~RegisterMap() = default;

  // Number of holding registers starting at address 0.
  virtual uint16_t holdingCount() const = 0;

  virtual uint16_t readHolding(uint16_t address) const = 0;

  virtual bool isHoldingWritable(uint16_t address) const = 0;

  // Called only after isHoldingWritable returned true for every address in
  // the request.
  virtual bool writeHolding(uint16_t address, uint16_t value) = 0;
};

// Processes one complete Modbus TCP application data unit. Returns the number
// of bytes written to response, or 0 when the request is not a valid Modbus
// TCP frame and should be ignored. A malformed PDU inside a valid MBAP frame
// produces a Modbus exception response instead.
size_t process(const uint8_t* request, size_t requestLength,
               RegisterMap& registers, uint8_t* response,
               size_t responseCapacity);

}  // namespace modbus
