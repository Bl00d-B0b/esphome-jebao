#pragma once

#include <utility>
#include <vector>

#include "esphome/components/jebao/gizwits.h"
#include "esphome/components/jebao/jebao_serial.h"
#include "esphome/components/select/select.h"

namespace esphome::jebao {

/// One field with a value per option. The state follows the main board's status, not the command.
class JebaoSerialSelect final : public select::Select, public Parented<JebaoSerial> {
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

/// Gizwits: one enum datapoint, a value per option.
class JebaoGizwitsSelect final : public select::Select, public Parented<JebaoGizwits> {
 public:
  void set_datapoint(uint8_t attr, uint8_t bit, uint8_t bits, std::vector<uint8_t> values) {
    this->attr_ = attr;
    this->bit_ = bit;
    this->bits_ = bits;
    this->values_ = std::move(values);
    this->parent_->add_on_status_callback([this](const GizwitsStatus &) {
      const uint32_t value = this->parent_->get_bits(this->bit_, this->bits_);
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
      this->parent_->write_bits(this->attr_, this->bit_, this->bits_, this->values_[index]);
  }

  std::vector<uint8_t> values_;
  uint8_t attr_{0};
  uint8_t bit_{0};
  uint8_t bits_{1};
};

}  // namespace esphome::jebao
