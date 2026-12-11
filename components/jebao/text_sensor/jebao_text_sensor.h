#pragma once

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "esphome/components/jebao/doser.h"
#include "esphome/components/jebao/jebao.h"
#include "esphome/components/text_sensor/text_sensor.h"

namespace esphome::jebao {

/// Model name the main board answers to command 03 ("MOW-22M"); "unknown" until a valid answer.
class JebaoModelTextSensor final : public text_sensor::TextSensor, public Parented<JebaoHub> {
 public:
  void register_listener() {
    this->publish_state("unknown");
    this->parent_->add_on_model_callback([this](const std::string &model) { this->publish_state(model); });
  }
};

/// One status field by option name as the main board reports it; a value without an option as its number.
class JebaoFieldTextSensor final : public text_sensor::TextSensor, public Parented<Jebao> {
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

/// One status field as the names of its set bits, comma separated ("Undervoltage, Locked rotor"); OK with none
/// set. A set bit without a name shows as its number.
class JebaoBitsTextSensor final : public text_sensor::TextSensor, public Parented<Jebao> {
 public:
  void set_field(uint8_t field, std::vector<uint8_t> bits, std::vector<const char *> names) {
    this->field_ = field;
    this->bits_ = std::move(bits);
    this->names_ = std::move(names);
    this->parent_->add_on_status_callback([this](const StatusBlock &status) {
      const uint8_t value = status[this->field_];
      if (value == 0) {
        this->publish_state("OK");
        return;
      }
      std::string text;
      for (uint8_t bit = 0; bit < 8; bit++) {
        if ((value & (1 << bit)) == 0)
          continue;
        if (!text.empty())
          text += ", ";
        const char *name = nullptr;
        for (size_t i = 0; i < this->bits_.size(); i++) {
          if (this->bits_[i] == bit)
            name = this->names_[i];
        }
        if (name != nullptr) {
          text += name;
        } else {
          text += static_cast<char>('0' + bit);
        }
      }
      this->publish_state(text);
    });
  }

 protected:
  std::vector<uint8_t> bits_;
  std::vector<const char *> names_;
  uint8_t field_{0};
};

/// Gizwits: the MCU clock, date [year / 100, year % 100, month, day] and time [0, hour, minute, second].
class JebaoDoserClockTextSensor final : public text_sensor::TextSensor, public Parented<JebaoDoser> {
 public:
  void register_listener() {
    this->parent_->add_on_status_callback([this](const DoserStatus &status) {
      const uint8_t *ymd = &status[this->parent_->get_clock_date_byte()];
      const uint8_t *hms = &status[this->parent_->get_clock_time_byte()];
      bool zero = true;
      for (size_t i = 0; i < 4; i++)
        zero &= ymd[i] == 0 && hms[i] == 0;
      if (zero) {
        this->publish_state("not set");
        return;
      }
      char text[32];
      snprintf(text, sizeof(text), "%02u%02u-%02u-%02u %02u:%02u:%02u", ymd[0], ymd[1], ymd[2], ymd[3], hms[1], hms[2],
               hms[3]);
      this->publish_state(text);
    });
  }
};

/// Gizwits: dosing times of one schedule by time of day, e.g. "08:00 1ml, 20:30 300ml"; "none" without a dose.
class JebaoDoserScheduleTextSensor final : public text_sensor::TextSensor, public Parented<JebaoDoser> {
 public:
  void set_schedule(uint16_t offset) {
    this->offset_ = offset;
    this->parent_->add_on_status_callback([this](const DoserStatus &) {
      std::string text;
      for (const auto &dose : this->parent_->get_schedule(this->offset_)) {
        char item[24];
        snprintf(item, sizeof(item), "%s%02u:%02u %uml", text.empty() ? "" : ", ", dose.hour, dose.minute, dose.ml);
        // Home Assistant keeps 255 characters of a state
        if (text.size() + strlen(item) > 250) {
          text += ", ...";
          break;
        }
        text += item;
      }
      this->publish_state(text.empty() ? "none" : text);
    });
  }

 protected:
  uint16_t offset_{0};
};

}  // namespace esphome::jebao
