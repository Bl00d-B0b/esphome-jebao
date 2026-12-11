#pragma once

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/jebao/doser.h"
#include "esphome/components/jebao/jebao.h"

namespace esphome::jebao {

/// One status field: on while any bit of the mask is set.
class JebaoFieldBinarySensor final : public binary_sensor::BinarySensor, public Parented<Jebao> {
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

/// MD-4: an alert/fault bool in its own byte (bit 0).
class JebaoDoserBinarySensor final : public binary_sensor::BinarySensor, public Parented<JebaoDoser> {
 public:
  void set_offset(uint16_t offset) {
    this->offset_ = offset;
    this->parent_->add_on_status_callback(
        [this](const DoserStatus &status) { this->publish_state((status[this->offset_] & 1) != 0); });
  }

 protected:
  uint16_t offset_{0};
};

}  // namespace esphome::jebao
