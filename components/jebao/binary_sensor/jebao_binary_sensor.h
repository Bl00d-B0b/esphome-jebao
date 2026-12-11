#pragma once

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/jebao/gizwits.h"
#include "esphome/components/jebao/jebao_serial.h"

namespace esphome::jebao {

/// One status field: on while any bit of the mask is set.
class JebaoSerialBinarySensor final : public binary_sensor::BinarySensor, public Parented<JebaoSerial> {
 public:
  void set_field(uint8_t field, uint8_t bitmask) {
    this->field_ = field;
    this->bitmask_ = bitmask;
    this->parent_->add_on_status_callback(
        [this](const StatusBlock &status) { this->publish_state((status[this->field_] & this->bitmask_) != 0); });
  }

 protected:
  uint8_t field_{0};
  uint8_t bitmask_{0xFF};
};

/// Gizwits: one status byte, on while any bit of the mask is set.
class JebaoGizwitsBinarySensor final : public binary_sensor::BinarySensor, public Parented<JebaoGizwits> {
 public:
  void set_datapoint(uint16_t offset, uint8_t bitmask) {
    this->offset_ = offset;
    this->bitmask_ = bitmask;
    this->parent_->add_on_status_callback(
        [this](const GizwitsStatus &status) { this->publish_state((status[this->offset_] & this->bitmask_) != 0); });
  }

 protected:
  uint16_t offset_{0};
  uint8_t bitmask_{0xFF};
};

}  // namespace esphome::jebao
