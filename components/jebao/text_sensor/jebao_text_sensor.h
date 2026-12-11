#pragma once

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "esphome/components/jebao/gizwits.h"
#include "esphome/components/jebao/jebao_serial.h"
#include "esphome/components/text_sensor/text_sensor.h"

namespace esphome::jebao {

/// Model the main board reports: a pump its name ("MOW-22M"), a Gizwits device its product key. Shown by option name,
/// without an option as reported; "unknown" until a valid answer.
class JebaoModelTextSensor final : public text_sensor::TextSensor, public Parented<JebaoHub> {
 public:
  void set_options(std::vector<const char *> models, std::vector<const char *> names) {
    this->models_ = std::move(models);
    this->names_ = std::move(names);
  }
  void register_listener() {
    this->publish_state("unknown");
    this->parent_->add_on_model_callback([this](const std::string &model) {
      for (size_t i = 0; i < this->models_.size(); i++) {
        if (model == this->models_[i]) {
          this->publish_state(this->names_[i]);
          return;
        }
      }
      this->publish_state(model);
    });
  }

 protected:
  std::vector<const char *> models_;
  std::vector<const char *> names_;
};

/// One status field by option name as the main board reports it; a value without an option as its number.
class JebaoSerialTextSensor final : public text_sensor::TextSensor, public Parented<JebaoSerial> {
 public:
  void set_field(uint8_t field, std::vector<uint8_t> values, std::vector<const char *> names) {
    this->field_ = field;
    this->values_ = std::move(values);
    this->names_ = std::move(names);
    this->parent_->add_on_status_callback([this](const StatusBlock &status) {
      const uint8_t value = status[this->field_];
      for (size_t i = 0; i < this->values_.size(); i++) {
        if (this->values_[i] == value) {
          this->publish_state(this->names_[i]);
          return;
        }
      }
      char text[8];
      snprintf(text, sizeof(text), "%u", value);
      this->publish_state(text);
    });
  }

 protected:
  std::vector<uint8_t> values_;
  std::vector<const char *> names_;
  uint8_t field_{0};
};

/// The names of the set bits, comma separated ("Undervoltage, Locked rotor"); OK with none set. A set bit without a
/// name shows as its number.
inline std::string bits_text(uint8_t value, const std::vector<uint8_t> &bits, const std::vector<const char *> &names) {
  if (value == 0)
    return "OK";
  std::string text;
  for (uint8_t bit = 0; bit < 8; bit++) {
    if ((value & (1 << bit)) == 0)
      continue;
    if (!text.empty())
      text += ", ";
    const char *name = nullptr;
    for (size_t i = 0; i < bits.size(); i++) {
      if (bits[i] == bit)
        name = names[i];
    }
    if (name != nullptr) {
      text += name;
    } else {
      text += static_cast<char>('0' + bit);
    }
  }
  return text;
}

/// One status field as the names of its set bits.
class JebaoSerialBitsTextSensor final : public text_sensor::TextSensor, public Parented<JebaoSerial> {
 public:
  void set_field(uint8_t field, std::vector<uint8_t> bits, std::vector<const char *> names) {
    this->field_ = field;
    this->bits_ = std::move(bits);
    this->names_ = std::move(names);
    this->parent_->add_on_status_callback([this](const StatusBlock &status) {
      this->publish_state(bits_text(status[this->field_], this->bits_, this->names_));
    });
  }

 protected:
  std::vector<uint8_t> bits_;
  std::vector<const char *> names_;
  uint8_t field_{0};
};

/// Gizwits: one status byte as the names of its set bits.
class JebaoGizwitsBitsTextSensor final : public text_sensor::TextSensor, public Parented<JebaoGizwits> {
 public:
  void set_datapoint(uint16_t offset, std::vector<uint8_t> bits, std::vector<const char *> names) {
    this->offset_ = offset;
    this->bits_ = std::move(bits);
    this->names_ = std::move(names);
    this->parent_->add_on_status_callback([this](const GizwitsStatus &status) {
      this->publish_state(bits_text(status[this->offset_], this->bits_, this->names_));
    });
  }

 protected:
  std::vector<uint8_t> bits_;
  std::vector<const char *> names_;
  uint16_t offset_{0};
};

}  // namespace esphome::jebao
