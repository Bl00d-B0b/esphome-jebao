#pragma once

#include "esphome/components/jebao/gizwits.h"
#include "esphome/components/jebao/jebao_serial.h"
#include "esphome/components/sensor/sensor.h"

namespace esphome::jebao {

/// Raw value of one status field.
class JebaoSerialSensor final : public sensor::Sensor, public Parented<JebaoSerial> {
 public:
  void set_field(uint8_t field) {
    this->field_ = field;
    this->parent_->add_on_status_callback(
        [this](const StatusBlock &status) { this->publish_state(status[this->field_]); });
  }

 protected:
  uint8_t field_{0};
};

/// Gizwits: one uint8 datapoint.
class JebaoGizwitsSensor final : public sensor::Sensor, public Parented<JebaoGizwits> {
 public:
  void set_offset(uint16_t offset) {
    this->offset_ = offset;
    this->parent_->add_on_status_callback(
        [this](const GizwitsStatus &status) { this->publish_state(status[this->offset_]); });
  }

 protected:
  uint16_t offset_{0};
};

}  // namespace esphome::jebao
