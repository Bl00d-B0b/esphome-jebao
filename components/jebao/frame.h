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

}  // namespace esphome::jebao
