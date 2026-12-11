#pragma once

#include "esphome/core/defines.h"

#ifdef USE_JEBAO_PROGRAM

#include <utility>
#include <vector>

#include "esphome/components/datetime/time_entity.h"
#include "esphome/components/jebao/jebao_serial.h"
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

/// A slot setting the set frame carries.
class ProgramValue {
 public:
  virtual void restore() = 0;
  /// The stored byte; of a select the option index.
  virtual uint8_t value() const = 0;
};

class ProgramSelect final : public select::Select, public ProgramValue, public Parented<JebaoProgram> {
 public:
  void set_initial(uint8_t initial) { this->initial_ = initial; }
  void restore() override;
  uint8_t value() const override { return this->active_index().value_or(0); }

 protected:
  void control(size_t index) override;

  ESPPreferenceObject pref_;
  uint8_t initial_{0};
};

class ProgramNumber final : public number::Number, public ProgramValue, public Parented<JebaoProgram> {
 public:
  void set_initial(uint8_t initial) { this->initial_ = initial; }
  void restore() override;
  uint8_t value() const override { return static_cast<uint8_t>(this->state); }

 protected:
  void control(float value) override;

  ESPPreferenceObject pref_;
  uint8_t initial_{0};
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
  /// One per program field, in their order
  std::vector<ProgramValue *> values;
};

/// What a field carries in a slot of one mode instead of the slot's setting: a fixed value or another status field.
struct ProgramOverride {
  uint8_t mode;
  uint8_t arg;
  bool copy;
};

/// A status field the slots set. values: the byte of each option of a select, empty for a number.
struct ProgramField {
  uint8_t field;
  std::vector<uint8_t> values;
  std::vector<ProgramOverride> overrides;
};

/// Most fields a slot sets besides its mode
static constexpr size_t PROGRAM_MAX_FIELDS = 6;

/// Day schedule on the ESP, as stock keeps it. The Enabled switch is kept on the ESP. Inside a slot the set frame
/// carries the main board's program flag and the slot's values in the program fields; outside the slots the
/// flag is 0, so the pump runs its manual settings and a gap never stops it (stock sends auto mode Stop there).
class JebaoProgram final : public Component, public ProgramOwner, public Parented<JebaoSerial> {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  /// The program flag and the running slot's values go into every set frame, so a change elsewhere keeps them
  /// in step. Nothing is written before the schedule has been checked with a valid time.
  void apply_program(StatusBlock &image) override;

  void set_time(time::RealTimeClock *time) { this->time_ = time; }
  /// The mode field and the byte of each mode option.
  void set_mode(uint8_t field, std::vector<uint8_t> values) {
    this->mode_field_ = field;
    this->mode_values_ = std::move(values);
  }
  void add_field(uint8_t field, std::vector<uint8_t> values) {
    this->fields_.push_back({field, std::move(values), {}});
  }
  /// For the field added last.
  void add_override(uint8_t mode, bool copy, uint8_t arg) {
    this->fields_.back().overrides.push_back({mode, arg, copy});
  }
  void add_slot(ProgramSwitch *enabled, ProgramTime *start, ProgramTime *end, ProgramSelect *mode) {
    this->slots_.push_back({enabled, start, end, mode, {}});
  }
  /// For the slot added last, in the order of the fields.
  void add_slot_value(ProgramValue *value) { this->slots_.back().values.push_back(value); }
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
  /// The slot's mode and fields as the set frame carries them; returns how many. source: the status the
  /// copied fields are read from.
  size_t slot_fields_(const ProgramSlot &slot, const StatusBlock &source, FieldValue *out) const;

  std::vector<ProgramSlot> slots_;
  std::vector<ProgramField> fields_;
  std::vector<uint8_t> mode_values_;
  time::RealTimeClock *time_{nullptr};
  ProgramSwitch *enabled_switch_{nullptr};
  uint32_t last_check_{0};
  uint32_t last_send_{0};
  uint8_t mode_field_{0};
  uint8_t tries_{0};
  int active_{-1};
  bool checked_{false};
  bool dirty_{true};
};

}  // namespace esphome::jebao

#endif  // USE_JEBAO_PROGRAM
