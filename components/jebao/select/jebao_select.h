#pragma once

#include <utility>
#include <vector>

#include "esphome/components/jebao/doser.h"
#include "esphome/components/jebao/jebao.h"
#include "esphome/components/select/select.h"

namespace esphome::jebao {

/// One field with a value per option. The state follows the main board's status, not the command.
class JebaoSelect final : public select::Select, public Parented<Jebao> {
 public:
  void set_field(uint8_t field, std::vector<uint8_t> values) {
    this->field_ = field;
    this->values_ = std::move(values);
    this->parent_->add_on_status_callback([this](const StatusBlock &status) {
      const uint8_t value = status[this->field_];
      for (size_t i = 0; i < this->values_.size(); i++) {
        if (this->values_[i] == value) {
          this->publish_state(i);
          return;
        }
      }
    });
  }

 protected:
  void control(size_t index) override {
    if (index < this->values_.size())
      this->parent_->set_field(this->field_, this->values_[index]);
  }

  std::vector<uint8_t> values_;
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
