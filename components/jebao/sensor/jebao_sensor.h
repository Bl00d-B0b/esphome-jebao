#pragma once

#include "esphome/components/jebao/doser.h"
#include "esphome/components/jebao/jebao.h"
#include "esphome/components/sensor/sensor.h"

namespace esphome::jebao {

/// Raw value of one status field.
class JebaoSensor final : public sensor::Sensor, public Parented<Jebao> {
 public:
  void set_field(uint8_t field) {
    this->field_ = field;
    this->parent_->add_on_status_callback(
        [this](const StatusBlock &status) { this->publish_state(status[this->field_]); });
  }

 protected:
  uint8_t field_{0};
};

/// MD-4: one read-only uint8 attribute.
class JebaoDoserSensor final : public sensor::Sensor, public Parented<JebaoDoser> {
 public:
  void set_offset(uint16_t offset) {
    this->offset_ = offset;
    this->parent_->add_on_status_callback(
        [this](const DoserStatus &status) { this->publish_state(status[this->offset_]); });
  }

 protected:
  uint16_t offset_{0};
};

/// MD-4: daily volume of one channel's schedule (ml).
class JebaoDoserDailyVolumeSensor final : public sensor::Sensor, public Parented<JebaoDoser> {
 public:
  void set_channel(uint8_t channel) {
    this->channel_ = channel;
    this->parent_->add_on_status_callback([this](const DoserStatus &) {
      uint32_t ml = 0;
      for (const auto &dose : this->parent_->get_schedule(this->channel_))
        ml += dose.ml;
      this->publish_state(ml);
    });
  }

 protected:
  uint8_t channel_{1};
};

}  // namespace esphome::jebao
