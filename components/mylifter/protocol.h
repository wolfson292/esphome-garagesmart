#pragma once
// myLIFTER wire protocol. See docs/PROTOCOL.md.
#include <array>
#include <cstdint>

namespace esphome::mylifter {

// Every frame, both ways: [command][payload length][payload...], little-endian.
enum Command : uint8_t {
  CMD_NACK = 0x00,     // 00 len <cmd> <reason>
  CMD_ACK = 0x01,      // 01 len <cmd>
  CMD_PASSKEY = 0x03,  // no payload: get (needs the pairing button); 6 bytes: authenticate
  CMD_CLEAR_ERROR = 0x06,
  CMD_MOVE = 0x23,
};

enum NackReason : uint8_t { NACK_BAD_PASSKEY = 0x10, NACK_PASSKEY_NOT_READY = 0x11 };

// Codes 7 and 8 (override: ignore the Smart Point limits) exist but are deliberately left out.
enum MoveCode : uint8_t { MOVE_STOP = 0, MOVE_UP = 1, MOVE_DOWN = 2, MOVE_SMART_UP = 3, MOVE_SMART_DOWN = 4 };

struct MoveReply {
  uint8_t status;  // 0 stopped, 1 moving
  uint8_t error;
  int32_t position;
  uint16_t load;
};

inline std::array<uint8_t, 8> encode_move(uint8_t code, uint8_t speed, int32_t average_position) {
  const auto p = static_cast<uint32_t>(average_position);
  return {CMD_MOVE, 6, code, speed, uint8_t(p), uint8_t(p >> 8), uint8_t(p >> 16), uint8_t(p >> 24)};
}

inline std::array<uint8_t, 8> encode_passkey(uint64_t key) {
  return {CMD_PASSKEY,        6,
          uint8_t(key),       uint8_t(key >> 8),
          uint8_t(key >> 16), uint8_t(key >> 24),
          uint8_t(key >> 32), uint8_t(key >> 40)};
}

inline uint64_t decode_passkey(const uint8_t *payload) {
  uint64_t key = 0;
  for (int i = 0; i < 6; i++)
    key |= uint64_t(payload[i]) << (8 * i);
  return key;
}

// Notifications are always 20 bytes; bytes past the declared length are leftovers from older replies.
inline bool decode_move_reply(const uint8_t *data, uint16_t len, MoveReply &out) {
  if (len < 10 || data[0] != CMD_MOVE || data[1] < 8)
    return false;
  out.status = data[2];
  out.error = data[3];
  out.position = static_cast<int32_t>(uint32_t(data[4]) | uint32_t(data[5]) << 8 | uint32_t(data[6]) << 16 |
                                      uint32_t(data[7]) << 24);
  out.load = uint16_t(data[8] | data[9] << 8);
  return true;
}

// 128 and up are warnings/information, except 255.
inline bool is_hard_error(uint8_t error) { return (error != 0 && error < 128) || error == 255; }

inline const char *error_to_string(uint8_t error) {
  switch (error) {
    case 0:
      return "OK";
    case 1:
      return "Overweight";
    case 2:
      return "Over current";
    case 3:
      return "Temperature out of range";
    case 4:
      return "Duty cycle exceeded";
    case 5:
      return "Encoder fail";
    case 6:
      return "Encoder shift";
    case 7:
      return "Limit switch hit";
    case 8:
      return "Limit switch stuck";
    case 9:
      return "Sync error";
    case 10:
      return "Sync timeout";
    case 11:
      return "Not moving";
    case 12:
      return "Wrong direction";
    case 13:
      return "Calibration failed";
    case 14:
      return "Current wrong";
    case 16:
      return "Voltage low";
    case 17:
      return "Voltage high";
    case 129:
      return "Reached Smart Point";
    case 130:
      return "Reference not set";
    case 131:
      return "Smart Point not set";
    case 132:
      return "Approaching duty cycle limit";
    case 134:
      return "End of travel";
    case 135:
      return "Calibration successful";
    case 136:
      return "Maximum travel";
    case 255:
      return "Lifter error";
    default:
      return "Unknown error";
  }
}

}  // namespace esphome::mylifter
