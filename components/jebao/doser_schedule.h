#pragma once

#include "esphome/core/defines.h"

#ifdef USE_JEBAO_SCHEDULE

#include <cmath>

#include "esphome/components/datetime/time_entity.h"
#include "esphome/components/jebao/gizwits.h"
#include "esphome/components/number/number.h"

namespace esphome::jebao {

/// Gizwits: time of one schedule slot (hour, minute). The state follows the main board's status.
class DoserSlotTime final : public datetime::TimeEntity, public Parented<JebaoGizwits> {
 public:
  void set_slot(uint8_t attr, uint16_t schedule, uint8_t index) {
    this->attr_ = attr;
    this->offset_ = schedule + index * 4;
    this->parent_->add_on_status_callback([this](const GizwitsStatus &status) {
      const uint8_t hour = status[this->offset_];
      const uint8_t minute = status[this->offset_ + 1];
      // not a time: nothing to show
      if (hour > 23 || minute > 59)
        return;
      if (this->has_state() && hour == this->hour_ && minute == this->minute_)
        return;
      this->hour_ = hour;
      this->minute_ = minute;
      this->second_ = 0;
      this->publish_state();
    });
  }

 protected:
  void control(const datetime::TimeCall &call) override {
    const uint8_t slot[] = {call.get_hour().value_or(this->hour_), call.get_minute().value_or(this->minute_)};
    this->parent_->write_bytes(this->attr_, this->offset_, slot, sizeof(slot));
  }

  uint16_t offset_{0};
  uint8_t attr_{0};
};

/// Gizwits: volume of one schedule slot (ml, uint16 big-endian); 0 does not dose.
class DoserSlotVolume final : public number::Number, public Parented<JebaoGizwits> {
 public:
  void set_slot(uint8_t attr, uint16_t schedule, uint8_t index) {
    this->attr_ = attr;
    this->offset_ = schedule + index * 4 + 2;
    this->parent_->add_on_status_callback([this](const GizwitsStatus &status) {
      const uint16_t ml = (status[this->offset_] << 8) | status[this->offset_ + 1];
      if (!this->has_state() || this->state != ml)
        this->publish_state(ml);
    });
  }

 protected:
  void control(float value) override {
    const auto ml = static_cast<uint16_t>(std::lround(value));
    const uint8_t slot[] = {static_cast<uint8_t>(ml >> 8), static_cast<uint8_t>(ml)};
    this->parent_->write_bytes(this->attr_, this->offset_, slot, sizeof(slot));
  }

  uint16_t offset_{0};
  uint8_t attr_{0};
};

}  // namespace esphome::jebao

#endif  // USE_JEBAO_SCHEDULE
