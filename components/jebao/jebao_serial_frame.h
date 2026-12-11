#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace esphome::jebao {

/// F5 0A link: the status image and the set frame. No ESPHome dependencies.

/// Fault bits of the error byte the stock firmware reads (0-5); bits 6-7 are dropped.
static constexpr uint8_t ERROR_MASK = 0x3F;

static constexpr uint8_t CMD_SET = 0x02;
/// Most fields a status can carry
static constexpr size_t MAX_FIELDS = 30;
/// The command byte, the fields and one unused byte
using StatusBlock = std::array<uint8_t, MAX_FIELDS + 2>;
/// 02, the fields without the error field, 00
using SetFrame = std::array<uint8_t, MAX_FIELDS + 2>;

/// Status layout, from the configuration. A field is the index of its data byte in the status frame (command 01).
struct Layout {
  /// Fields in a status; one unused byte may follow them
  uint8_t fields;
  /// Read-only, not in the set frame; 0 = none
  uint8_t error_field;
  /// The main board's program flag; 0 = none
  uint8_t program_field;
};

/// Change one field of a status image; the error field and positions outside the status are ignored.
inline void set_image_field(StatusBlock &image, const Layout &layout, uint8_t field, uint8_t value) {
  if (field == 0 || field == layout.error_field || field > layout.fields)
    return;
  image[field] = value;
}

/// Without a program on the ESP nothing sets the program flag: it is sent as 0.
inline void clear_program_flag(StatusBlock &image, const Layout &layout) {
  if (layout.program_field != 0)
    image[layout.program_field] = 0;
}

/// Set frame from a status image: 02, the fields without the error field, then 00. Returns the frame length.
inline size_t build_set_frame(const StatusBlock &image, const Layout &layout, SetFrame &out) {
  size_t n = 0;
  out[n++] = CMD_SET;
  for (size_t field = 1; field <= layout.fields; field++) {
    if (field != layout.error_field)
      out[n++] = image[field];
  }
  out[n++] = 0x00;
  return n;
}

/// Set frames and the changes no status shows yet. The ack has no number, so only a status confirms a change; every
/// set frame is the latest status with the changes that are left.
class SetTracker {
 public:
  /// The set ack comes 0.1-1 s after the set frame
  static constexpr uint32_t ACK_TIMEOUT_MS = 1000;
  /// Two status polls
  static constexpr uint32_t CONFIRM_MS = 3500;
  static constexpr uint8_t MAX_TRIES = 3;

  enum Action : uint8_t { WAIT, SEND, NO_ACK, NOT_TAKEN };

  void change(uint8_t field, uint8_t value) {
    this->values_[field] = value;
    this->changed_ |= 1UL << field;
  }
  /// A new set of tries.
  void restart() { this->tries_ = 0; }
  void sent(uint32_t now) {
    // an ack that late does not come any more
    if (now - this->sent_ >= ACK_TIMEOUT_MS)
      this->waiting_ = 0;
    this->sent_ = now;
    this->waiting_++;
    this->tries_++;
  }
  void acked() {
    if (this->waiting_ > 0)
      this->waiting_--;
  }
  void clear() {
    this->changed_ = 0;
    this->waiting_ = 0;
  }
  bool busy() const { return this->waiting_ > 0 || this->changed_ != 0; }

  /// A status that arrives before the ack of each set frame may be older than the last one: it confirms nothing.
  void confirm(const StatusBlock &status) {
    if (this->waiting_ > 0)
      return;
    for (uint8_t field = 1; field <= MAX_FIELDS; field++) {
      if (status[field] == this->values_[field])
        this->changed_ &= ~(1UL << field);
    }
  }

  void apply(StatusBlock &image, const Layout &layout) const {
    for (uint8_t field = 1; field <= layout.fields; field++) {
      if ((this->changed_ & (1UL << field)) != 0)
        set_image_field(image, layout, field, this->values_[field]);
    }
  }

  /// What to do now: SEND again, or give up without an ack or because the status keeps other values.
  Action poll(uint32_t now) const {
    if (!this->busy() || now - this->sent_ < (this->waiting_ > 0 ? ACK_TIMEOUT_MS : CONFIRM_MS))
      return WAIT;
    if (this->tries_ < MAX_TRIES)
      return SEND;
    return this->waiting_ > 0 ? NO_ACK : NOT_TAKEN;
  }

 protected:
  StatusBlock values_{};
  uint32_t changed_{0};
  uint32_t sent_{0};
  uint8_t tries_{0};
  /// Set frames without an ack yet
  uint8_t waiting_{0};
};

}  // namespace esphome::jebao
