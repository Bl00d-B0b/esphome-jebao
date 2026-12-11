#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace esphome::jebao {

/// Gizwits serial protocol v4, module <-> MCU. No ESPHome dependencies.
///   FF FF | len (2 B, cmd..sum) | cmd | sn | flags (2 B) | payload | sum (len..payload, mod 256)
/// A 0xFF after the header is followed by a stuffed 0x55, which is in neither len nor sum.

static constexpr uint8_t GIZWITS_HEADER = 0xFF;
static constexpr uint8_t GIZWITS_STUFF = 0x55;
/// FF FF len len cmd sn flags flags sum
static constexpr size_t GIZWITS_OVERHEAD = 9;

/// Wire bytes of one frame, appended to out.
inline void gizwits_encode(uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len, std::vector<uint8_t> &out) {
  const uint16_t flen = len + GIZWITS_OVERHEAD - 4;
  uint8_t sum = 0;
  auto put = [&out](uint8_t byte) {
    out.push_back(byte);
    if (byte == GIZWITS_HEADER)
      out.push_back(GIZWITS_STUFF);
  };
  auto add = [&sum, &put](uint8_t byte) {
    sum += byte;
    put(byte);
  };
  out.push_back(GIZWITS_HEADER);
  out.push_back(GIZWITS_HEADER);
  add(flen >> 8);
  add(flen);
  add(cmd);
  add(sn);
  add(0x00);
  add(0x00);
  for (size_t i = 0; i < len; i++)
    add(payload[i]);
  put(sum);
}

/// Frame receiver: feed it the bytes of the UART; the frame is valid until the next feed().
class GizwitsDecoder {
 public:
  enum Result : uint8_t {
    NONE,
    FRAME,
    /// cmd() and sn() are those of the bad frame
    BAD_CHECKSUM,
    /// dropped: the length is below a frame without payload or above max_frame
    BAD_LENGTH,
  };

  explicit GizwitsDecoder(size_t max_frame) : max_frame_(max_frame) { this->buf_.reserve(max_frame); }

  Result feed(uint8_t byte) {
    if (this->done_)
      this->reset();
    const size_t len = this->buf_.size();
    if (len < 2) {
      if (byte == GIZWITS_HEADER) {
        this->buf_.push_back(byte);
      } else {
        this->buf_.clear();
      }
      return NONE;
    }
    // a length never starts with FF: one more FF is still the header
    if (len == 2 && byte == GIZWITS_HEADER)
      return NONE;
    if (this->escape_) {
      this->escape_ = false;
      if (byte == GIZWITS_STUFF)
        return NONE;
      // FF FF is only ever a header: the frame before it was cut off
      if (byte == GIZWITS_HEADER) {
        this->reset();
        this->buf_.assign(2, GIZWITS_HEADER);
        return NONE;
      }
    }
    this->buf_.push_back(byte);
    if (byte == GIZWITS_HEADER)
      this->escape_ = true;
    if (this->buf_.size() == 4) {
      const uint16_t flen = (this->buf_[2] << 8) | this->buf_[3];
      if (flen < GIZWITS_OVERHEAD - 4 || flen + 4u > this->max_frame_) {
        this->reset();
        return BAD_LENGTH;
      }
      this->need_ = flen + 4;
    }
    if (this->buf_.size() < 4 || this->buf_.size() < this->need_)
      return NONE;
    this->done_ = true;
    uint8_t sum = 0;
    for (size_t i = 2; i + 1 < this->buf_.size(); i++)
      sum += this->buf_[i];
    return sum == this->buf_.back() ? FRAME : BAD_CHECKSUM;
  }

  uint8_t cmd() const { return this->buf_[4]; }
  uint8_t sn() const { return this->buf_[5]; }
  const uint8_t *payload() const { return &this->buf_[8]; }
  size_t payload_size() const { return this->buf_.size() - GIZWITS_OVERHEAD; }

  /// Drop a frame that is not complete.
  void reset() {
    this->buf_.clear();
    this->escape_ = false;
    this->done_ = false;
    this->need_ = 0;
  }

 protected:
  std::vector<uint8_t> buf_;
  size_t max_frame_;
  size_t need_{0};
  bool escape_{false};
  bool done_{false};
};

/// What a frame is, for the log. 03, 04 and 05 carry an action in their first payload byte.
inline const char *gizwits_command_name(uint8_t cmd, const uint8_t *payload, size_t len) {
  const uint8_t action = len != 0 ? payload[0] : 0;
  switch (cmd) {
    case 0x01:
      return "device info request";
    case 0x02:
      return "device info ack";
    case 0x03:
      return action == 0x01 ? "write request" : action == 0x02 ? "status request" : "p0 request";
    case 0x04:
      return len == 0 ? "write ack" : action == 0x03 ? "status ack" : "p0 ack";
    case 0x05:
      return action == 0x04 ? "status report" : "p0 report";
    case 0x06:
      return "status report ack";
    case 0x07:
      return "heartbeat";
    case 0x08:
      return "heartbeat ack";
    case 0x09:
      return "Wi-Fi config request";
    case 0x0A:
      return "Wi-Fi config ack";
    case 0x0B:
      return "Wi-Fi reset request";
    case 0x0C:
      return "Wi-Fi reset ack";
    case 0x0D:
      return "Wi-Fi status report";
    case 0x0E:
      return "Wi-Fi status report ack";
    case 0x0F:
      return "MCU reboot request";
    case 0x10:
      return "MCU reboot ack";
    case 0x11:
      return "illegal message report";
    case 0x12:
      return "illegal message report ack";
    case 0x13:
      return "production test request";
    case 0x14:
      return "production test ack";
    case 0x15:
      return "binding mode request";
    case 0x16:
      return "binding mode ack";
    case 0x17:
      return "time request";
    case 0x18:
      return "time ack";
    case 0x19:
      return "OTA request";
    case 0x1A:
      return "OTA ack";
    case 0x1B:
      return "OTA ready";
    case 0x1C:
      return "OTA ready ack";
    case 0x1D:
      return "OTA data";
    case 0x1E:
      return "OTA data ack";
    case 0x1F:
      return "OTA stop";
    case 0x20:
      return "OTA stop ack";
    case 0x21:
      return "module info request";
    case 0x22:
      return "module info ack";
    case 0x27:
      return "OTA abort request";
    case 0x28:
      return "OTA abort ack";
    case 0x29:
      return "module reboot request";
    case 0x2A:
      return "module reboot ack";
    default:
      return "unknown";
  }
}

/// Wi-Fi status word of command 0D, sent high byte first. Bits the stock module sets and this component never
/// does: 0 SoftAP, 2 onboarding, 3 binding, 6 and 12 factory test, 13 BLE service, 14 app connected over BLE.
static constexpr uint16_t GIZWITS_WIFI_STATION = 1 << 1;
static constexpr uint16_t GIZWITS_WIFI_ROUTER = 1 << 4;
static constexpr uint16_t GIZWITS_WIFI_CLOUD = 1 << 5;
static constexpr uint8_t GIZWITS_WIFI_RSSI_SHIFT = 8;
static constexpr uint16_t GIZWITS_WIFI_CLIENT = 1 << 11;

/// RSSI level 0-7 of the stock module.
inline uint8_t gizwits_rssi_level(int dbm) {
  if (dbm < -99)
    return 0;
  if (dbm <= -81)
    return 1;
  if (dbm >= -55)
    return 7;
  // -80..-76 = 2, then one level per 5 dB up to -60..-56 = 6
  return 2 + (dbm + 80) / 5;
}

/// The status LED is green online and red offline. Without the router bit it stays green, so the bit is always set.
inline uint16_t gizwits_wifi_status(bool online, uint8_t rssi_level) {
  uint16_t status = GIZWITS_WIFI_STATION | GIZWITS_WIFI_ROUTER | ((rssi_level & 0x07) << GIZWITS_WIFI_RSSI_SHIFT);
  if (online)
    status |= GIZWITS_WIFI_CLOUD | GIZWITS_WIFI_CLIENT;
  return status;
}

/// How long the stock module waits for the reply to a frame of frame_len wire bytes before it sends it again.
inline uint32_t gizwits_reply_timeout_ms(size_t frame_len) { return 300 + frame_len * 1000 / 14400; }

/// Write flags (after the action byte of a 03 write): a big-endian mask of flag_bytes, bit k = writable attribute k.
inline void gizwits_set_flag(uint8_t *flags, size_t flag_bytes, uint8_t attr) {
  if (attr / 8 < flag_bytes)
    flags[flag_bytes - 1 - attr / 8] |= 1 << (attr % 8);
}

/// A reply carries the command of its request + 1 and the same sn.
inline bool gizwits_is_reply(uint8_t cmd, uint8_t sn, uint8_t request_cmd, uint8_t request_sn) {
  return cmd == static_cast<uint8_t>(request_cmd + 1) && sn == request_sn;
}

}  // namespace esphome::jebao
