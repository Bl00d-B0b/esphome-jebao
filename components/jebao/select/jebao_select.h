#pragma once

#include "esphome/components/jebao/doser.h"
#include "esphome/components/jebao/jebao.h"
#include "esphome/components/select/select.h"

namespace esphome::jebao {

/// Option index = field value. The state follows the main board's status, not the command.
class JebaoSelect final : public select::Select, public Parented<Jebao> {
 public:
  void set_field(uint8_t field) {
    this->field_ = field;
    this->parent_->add_on_status_callback([this](const StatusBlock &status) {
      uint8_t value = status[this->field_];
      if (value < this->size())
        this->publish_state(value);
    });
  }

 protected:
  void control(size_t index) override { this->parent_->set_field(this->field_, index); }

  uint8_t field_{0};
};

/// MD-4: calibration channel (CALSet, bits 18-20 = channel 1-8 as 0-7).
class JebaoDoserSelect final : public select::Select, public Parented<JebaoDoser> {
 public:
  void register_listener() {
    this->parent_->add_on_status_callback([this](const DoserStatus &) {
      const uint32_t index = this->parent_->get_bits(DOSER_ATTR_CALSET, DOSER_CALSET_BITS);
      if (index < this->size())
        this->publish_state(index);
    });
  }

 protected:
  void control(size_t index) override {
    this->parent_->write_bits(DOSER_ATTR_CALSET, DOSER_ATTR_CALSET, DOSER_CALSET_BITS, index);
  }
};

}  // namespace esphome::jebao
