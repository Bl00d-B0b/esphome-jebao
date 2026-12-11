#pragma once

#include <cmath>

#include "esphome/components/jebao/gizwits.h"
#include "esphome/components/jebao/jebao_serial.h"
#include "esphome/components/number/number.h"

namespace esphome::jebao {

/// One byte field. The state follows the main board's status, not the command.
class JebaoSerialNumber final : public number::Number, public Parented<JebaoSerial> {
 public:
  void set_field(uint8_t field) {
    this->field_ = field;
    this->parent_->add_on_status_callback(
        [this](const StatusBlock &status) { this->publish_state(status[this->field_]); });
  }

 protected:
  void control(float value) override {
    this->parent_->set_field(this->field_, static_cast<uint8_t>(std::lround(value)));
  }

  uint8_t field_{0};
};

/// Gizwits: one uint8 datapoint.
class JebaoGizwitsNumber final : public number::Number, public Parented<JebaoGizwits> {
 public:
  void set_datapoint(uint8_t attr, uint16_t offset) {
    this->attr_ = attr;
    this->offset_ = offset;
    this->parent_->add_on_status_callback(
        [this](const GizwitsStatus &status) { this->publish_state(status[this->offset_]); });
  }

 protected:
  void control(float value) override {
    this->parent_->write_value(this->attr_, this->offset_, static_cast<uint8_t>(std::lround(value)));
  }

  uint16_t offset_{0};
  uint8_t attr_{0};
};

}  // namespace esphome::jebao
