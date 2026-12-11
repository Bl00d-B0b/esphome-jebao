#include "program.h"

#ifdef USE_JEBAO_PROGRAM

#include <cmath>
#include <cstdio>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::jebao {

static const char *const TAG = "jebao.program";

static constexpr uint32_t CHECK_INTERVAL_MS = 1000;
// a set the status does not show is sent again, after FAST_TRIES a warning and only every SLOW_RESEND_MS
static constexpr uint32_t RESEND_MS = 6000;
static constexpr uint32_t SLOW_RESEND_MS = 300000;
static constexpr uint8_t FAST_TRIES = 5;

void ProgramSwitch::restore(bool initial) {
  this->pref_ = this->make_entity_preference<bool>(0, true);
  bool value = initial;
  this->pref_.load(&value);
  this->publish_state(value);
}

void ProgramSwitch::write_state(bool state) {
  this->publish_state(state);
  this->pref_.save(&state);
  this->parent_->slot_changed();
}

void ProgramSelect::restore() {
  this->pref_ = this->make_entity_preference<uint8_t>(0, true);
  uint8_t index = this->initial_;
  if (!this->pref_.load(&index) || !this->has_index(index))
    index = this->initial_;
  this->publish_state(index);
}

void ProgramSelect::control(size_t index) {
  this->publish_state(index);
  uint8_t value = index;
  this->pref_.save(&value);
  this->parent_->slot_changed();
}

void ProgramNumber::restore() {
  this->pref_ = this->make_entity_preference<uint8_t>(0, true);
  uint8_t value = this->initial_;
  this->pref_.load(&value);
  if (value < this->traits.get_min_value() || value > this->traits.get_max_value())
    value = this->initial_;
  this->publish_state(value);
}

void ProgramNumber::control(float value) {
  uint8_t stored = static_cast<uint8_t>(std::lround(value));
  this->publish_state(stored);
  this->pref_.save(&stored);
  this->parent_->slot_changed();
}

void ProgramTime::restore() {
  this->pref_ = this->make_entity_preference<datetime::TimeEntityRestoreState>(0, true);
  datetime::TimeEntityRestoreState stored{};
  if (this->pref_.load(&stored) && stored.hour < 24 && stored.minute < 60) {
    this->hour_ = stored.hour;
    this->minute_ = stored.minute;
  } else {
    this->hour_ = 0;
    this->minute_ = 0;
  }
  this->second_ = 0;
  this->publish_state();
}

void ProgramTime::control(const datetime::TimeCall &call) {
  if (call.get_hour().has_value())
    this->hour_ = *call.get_hour();
  if (call.get_minute().has_value())
    this->minute_ = *call.get_minute();
  // slots run on whole minutes
  this->second_ = 0;
  this->publish_state();
  datetime::TimeEntityRestoreState stored{this->hour_, this->minute_, 0};
  this->pref_.save(&stored);
  this->parent_->slot_changed();
}

void JebaoProgram::setup() {
  for (auto &slot : this->slots_) {
    slot.enabled->restore(false);
    slot.start->restore();
    slot.end->restore();
    slot.mode->restore();
    for (auto *value : slot.values)
      value->restore();
  }
  this->parent_->set_program(this);
  if (this->enabled_switch_ != nullptr)
    this->enabled_switch_->restore(false);
}

void JebaoProgram::loop() {
  const uint32_t now = millis();
  if (!this->dirty_ && now - this->last_check_ < CHECK_INTERVAL_MS)
    return;
  this->last_check_ = now;
  this->dirty_ = false;
  this->evaluate_();
}

int JebaoProgram::find_active_(uint16_t now) const {
  // Lowest slot wins, as stock walks 0..47; end at or before start runs over midnight; start == end = all day (stock)
  for (size_t i = 0; i < this->slots_.size(); i++) {
    const auto &slot = this->slots_[i];
    if (!slot.enabled->state)
      continue;
    const uint16_t start = slot.start->minutes();
    const uint16_t end = slot.end->minutes();
    if ((start < end && now >= start && now < end) || (start >= end && (now >= start || now < end)))
      return i;
  }
  return -1;
}

size_t JebaoProgram::slot_fields_(const ProgramSlot &slot, const StatusBlock &source, FieldValue *out) const {
  const uint8_t mode_index = slot.mode->value();
  const uint8_t mode = mode_index < this->mode_values_.size() ? this->mode_values_[mode_index] : 0;
  size_t count = 0;
  out[count++] = {this->mode_field_, mode};
  for (size_t i = 0; i < this->fields_.size(); i++) {
    const auto &field = this->fields_[i];
    uint8_t value = slot.values[i]->value();
    if (!field.values.empty())
      value = value < field.values.size() ? field.values[value] : 0;
    for (const auto &rule : field.overrides) {
      if (rule.mode == mode)
        value = rule.copy ? source[rule.arg] : rule.arg;
    }
    out[count++] = {field.field, value};
  }
  return count;
}

void JebaoProgram::apply_program(StatusBlock &image) {
  if (!this->checked_)
    return;
  const Layout &layout = this->parent_->get_layout();
  set_image_field(image, layout, layout.program_field, this->active_ >= 0 ? 1 : 0);
  if (this->active_ < 0)
    return;
  FieldValue fields[PROGRAM_MAX_FIELDS + 1];
  const size_t count = this->slot_fields_(this->slots_[this->active_], image, fields);
  for (size_t i = 0; i < count; i++)
    set_image_field(image, layout, fields[i].field, fields[i].value);
}

void JebaoProgram::evaluate_() {
  if (!this->parent_->has_status())
    return;
  const uint8_t program_field = this->parent_->get_layout().program_field;
  const auto &status = this->parent_->get_status();

  int active = -1;
  if (this->enabled_switch_ != nullptr && this->enabled_switch_->state) {
    const ESPTime time = this->time_->now();
    // no clock yet (boot): leave the main board as it is
    if (!time.is_valid()) {
      this->checked_ = false;
      return;
    }
    active = this->find_active_(time.hour * 60 + time.minute);
  }
  const bool timer = active >= 0;
  // program flag, then the slot's mode and fields
  FieldValue fields[PROGRAM_MAX_FIELDS + 2];
  size_t count = 0;
  fields[count++] = {program_field, uint8_t(timer ? 1 : 0)};
  if (timer)
    count += this->slot_fields_(this->slots_[active], status, fields + 1);

  // another slot or the flag changed: a fresh set of tries
  if (active != this->active_) {
    this->active_ = active;
    this->tries_ = 0;
  }
  this->checked_ = true;

  bool ok = true;
  for (size_t i = 0; i < count; i++)
    ok = ok && status[fields[i].field] == fields[i].value;
  if (ok) {
    this->tries_ = 0;
    return;
  }
  // without a current status nothing is sent and no try is used up: it goes out when the link is back
  if (!this->parent_->can_set())
    return;
  const uint32_t now = millis();
  if (this->tries_ != 0 && now - this->last_send_ < (this->tries_ > FAST_TRIES ? SLOW_RESEND_MS : RESEND_MS))
    return;
  if (this->tries_ == FAST_TRIES) {
    this->tries_++;
    if (timer) {
      ESP_LOGW(TAG, "Main board does not follow the program (slot %d)", active + 1);
    } else {
      ESP_LOGW(TAG, "Main board does not clear the program flag");
    }
    return;
  }
  if (this->tries_ < FAST_TRIES)
    this->tries_++;
  this->last_send_ = now;
  if (timer) {
    char text[4 * (PROGRAM_MAX_FIELDS + 1) + 1] = "";
    size_t pos = 0;
    for (size_t i = 1; i < count; i++)
      pos += snprintf(text + pos, sizeof(text) - pos, " %u", fields[i].value);
    ESP_LOGI(TAG, "Slot %d: program fields%s", active + 1, text);
  } else {
    ESP_LOGI(TAG, "No slot: program flag off");
  }
  // the set frame takes the program fields from apply_program()
  this->parent_->update_program();
}

void JebaoProgram::dump_config() {
  ESP_LOGCONFIG(TAG, "Jebao program:\n  Slots: %u", static_cast<unsigned>(this->slots_.size()));
}

}  // namespace esphome::jebao

#endif  // USE_JEBAO_PROGRAM
