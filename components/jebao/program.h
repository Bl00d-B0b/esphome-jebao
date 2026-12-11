#pragma once

#include "esphome/core/defines.h"

#ifdef USE_JEBAO_PROGRAM

#include <vector>

#include "esphome/components/datetime/time_entity.h"
#include "esphome/components/jebao/jebao.h"
#include "esphome/components/number/number.h"
#include "esphome/components/select/select.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/time/real_time_clock.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"

namespace esphome::jebao {

class JebaoProgram;

/// Slot settings are kept on the ESP in flash, as stock keeps its slots.
class ProgramSwitch final : public switch_::Switch, public Parented<JebaoProgram> {
 public:
  void restore(bool initial);

 protected:
  void write_state(bool state) override;

  ESPPreferenceObject pref_;
};

class ProgramSelect final : public select::Select, public Parented<JebaoProgram> {
 public:
  void restore(uint8_t initial);
  uint8_t value() const { return this->active_index().value_or(0); }

 protected:
  void control(size_t index) override;

  ESPPreferenceObject pref_;
};

class ProgramNumber final : public number::Number, public Parented<JebaoProgram> {
 public:
  void restore(uint8_t initial);
  uint8_t value() const { return static_cast<uint8_t>(this->state); }

 protected:
  void control(float value) override;

  ESPPreferenceObject pref_;
};

class ProgramTime final : public datetime::TimeEntity, public Parented<JebaoProgram> {
 public:
  void restore();
  /// Minute of the day.
  uint16_t minutes() const { return this->hour_ * 60 + this->minute_; }

 protected:
  void control(const datetime::TimeCall &call) override;

  ESPPreferenceObject pref_;
};

struct ProgramSlot {
  ProgramSwitch *enabled;
  ProgramTime *start;
  ProgramTime *end;
  ProgramSelect *mode;
  ProgramNumber *flow;
  ProgramNumber *frequency;
  ProgramSelect *wave;
};

/// Day schedule on the ESP, as stock keeps it. The Enabled switch is kept on the ESP. Inside a slot the set frame
/// carries the main board's program flag (TimerON) and the slot's values in the auto fields; outside the slots the
/// flag is 0, so the pump runs its manual settings and a gap never stops it (stock sends auto mode Stop there).
class JebaoProgram final : public Component, public Parented<Jebao> {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;

  void set_time(time::RealTimeClock *time) { this->time_ = time; }
  void add_slot(ProgramSwitch *enabled, ProgramTime *start, ProgramTime *end, ProgramSelect *mode, ProgramNumber *flow,
                ProgramNumber *frequency, ProgramSelect *wave) {
    this->slots_.push_back({enabled, start, end, mode, flow, frequency, wave});
  }
  /// MDP slot: the number is the slot's gears.
  void add_slot(ProgramSwitch *enabled, ProgramTime *start, ProgramTime *end, ProgramSelect *mode,
                ProgramNumber *gears) {
    this->slots_.push_back({enabled, start, end, mode, gears, nullptr, nullptr});
  }
  /// Program on/off, kept on the ESP.
  void set_enabled_switch(ProgramSwitch *enabled) { this->enabled_switch_ = enabled; }
  /// A slot setting changed.
  void slot_changed() {
    this->dirty_ = true;
    this->tries_ = 0;
  }

 protected:
  void evaluate_();
  /// Index of the slot running at this minute of the day, or -1.
  int find_active_(uint16_t now) const;
  /// The running slot's auto fields as the set frame carries them; returns how many.
  size_t slot_fields_(const ProgramSlot &slot, FieldValue *out) const;

  std::vector<ProgramSlot> slots_;
  time::RealTimeClock *time_{nullptr};
  ProgramSwitch *enabled_switch_{nullptr};
  uint32_t last_check_{0};
  uint32_t last_send_{0};
  uint8_t tries_{0};
  int active_{-1};
  bool dirty_{true};
};

}  // namespace esphome::jebao

#endif  // USE_JEBAO_PROGRAM
