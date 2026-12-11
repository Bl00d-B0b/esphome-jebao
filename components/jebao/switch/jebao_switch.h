#pragma once

#include "esphome/components/jebao/gizwits.h"
#include "esphome/components/jebao/jebao_serial.h"
#include "esphome/components/switch/switch.h"

namespace esphome::jebao {

/// One on/off field. The state follows the main board's status, not the command.
class JebaoSerialSwitch final : public switch_::Switch, public Parented<JebaoSerial> {
 public:
  void set_field(uint8_t field) {
    this->field_ = field;
    this->parent_->add_on_status_callback(
        [this](const StatusBlock &status) { this->publish_state(status[this->field_] != 0); });
  }

 protected:
  void write_state(bool state) override { this->parent_->set_field(this->field_, state ? 1 : 0); }

  uint8_t field_{0};
};

/// Gizwits: one bool datapoint.
class JebaoGizwitsSwitch final : public switch_::Switch, public Parented<JebaoGizwits> {
 public:
  void set_datapoint(uint8_t attr, uint8_t bit) {
    this->attr_ = attr;
    this->bit_ = bit;
    this->parent_->add_on_status_callback(
        [this](const GizwitsStatus &) { this->publish_state(this->parent_->get_bits(this->bit_, 1) != 0); });
  }

 protected:
  void write_state(bool state) override { this->parent_->write_bits(this->attr_, this->bit_, 1, state ? 1 : 0); }

  uint8_t attr_{0};
  uint8_t bit_{0};
};

}  // namespace esphome::jebao
