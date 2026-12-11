#include "program.h"

#ifdef USE_JEBAO_PROGRAM

#include <cmath>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::jebao {

static const char *const TAG = "jebao.program";

static constexpr uint32_t CHECK_INTERVAL_MS = 1000;
// MDP: slot gears default
static constexpr uint8_t MDP_DEFAULT_GEARS = 66;
// a set the status does not show is sent again, up to MAX_TRIES times
static constexpr uint32_t RESEND_MS = 6000;
static constexpr uint8_t MAX_TRIES = 5;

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

void ProgramSelect::restore(uint8_t initial) {
  this->pref_ = this->make_entity_preference<uint8_t>(0, true);
  uint8_t index = initial;
  if (!this->pref_.load(&index) || !this->has_index(index))
    index = initial;
  this->publish_state(index);
}

void ProgramSelect::control(size_t index) {
  this->publish_state(index);
  uint8_t value = index;
  this->pref_.save(&value);
  this->parent_->slot_changed();
}

void ProgramNumber::restore(uint8_t initial) {
  this->pref_ = this->make_entity_preference<uint8_t>(0, true);
  uint8_t value = initial;
  this->pref_.load(&value);
  if (value < this->traits.get_min_value() || value > this->traits.get_max_value())
    value = initial;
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
  const bool mdp = this->parent_->is_mdp();
  for (auto &slot : this->slots_) {
    slot.enabled->restore(false);
    slot.start->restore();
    slot.end->restore();
    slot.mode->restore(1);  // Classic; MDP: Auto
    slot.flow->restore(mdp ? MDP_DEFAULT_GEARS : 100);
    if (slot.frequency != nullptr)
      slot.frequency->restore(50);
    if (slot.wave != nullptr)
      slot.wave->restore(0);  // Pulse
  }
  this->parent_->set_program();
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
  // Lowest slot wins, as stock walks 0..47; end before start runs over midnight
  for (size_t i = 0; i < this->slots_.size(); i++) {
    const auto &slot = this->slots_[i];
    if (!slot.enabled->state)
      continue;
    const uint16_t start = slot.start->minutes();
    const uint16_t end = slot.end->minutes();
    if ((start < end && now >= start && now < end) || (start > end && (now >= start || now < end)))
      return i;
  }
  return -1;
}

size_t JebaoProgram::slot_fields_(const ProgramSlot &slot, FieldValue *out) const {
  const uint8_t mode = slot.mode->value();
  if (this->parent_->is_mdp()) {
    // gears only with Auto, as stock
    out[0] = {MDP_FIELD_AUTO_MODE, mode};
    out[1] = {MDP_FIELD_AUTO_GEARS, mode == MDP_AUTO_MODE_AUTO ? slot.flow->value() : uint8_t(0)};
    return 2;
  }
  // as stock: the flow of a Feed slot is Feed Time, of a Stop slot 0 (the hub sends the same)
  uint8_t flow = slot.flow->value();
  if (mode == AUTO_MODE_FEED) {
    flow = this->parent_->get_status()[FIELD_FEED_TIME];
  } else if (mode == AUTO_MODE_STOP) {
    flow = 0;
  }
  out[0] = {FIELD_AUTO_MODE, mode};
  out[1] = {FIELD_AUTO_FLOW, flow};
  out[2] = {FIELD_AUTO_FREQUENCY, slot.frequency->value()};
  out[3] = {FIELD_AUTO_WAVE, slot.wave->value()};
  return 4;
}

void JebaoProgram::evaluate_() {
  if (!this->parent_->has_status())
    return;
  const bool mdp = this->parent_->is_mdp();
  const uint8_t program_field = mdp ? uint8_t(MDP_FIELD_PROGRAM) : uint8_t(FIELD_PROGRAM);
  const auto &status = this->parent_->get_status();

  int active = -1;
  if (this->enabled_switch_ != nullptr && this->enabled_switch_->state) {
    const ESPTime time = this->time_->now();
    // no clock yet (boot): leave the main board as it is
    if (!time.is_valid())
      return;
    active = this->find_active_(time.hour * 60 + time.minute);
  }
  const bool timer = active >= 0;
  // program flag and up to four auto fields
  FieldValue fields[5];
  size_t count = 0;
  fields[count++] = {program_field, uint8_t(timer ? 1 : 0)};
  if (timer)
    count += this->slot_fields_(this->slots_[active], fields + 1);

  // another slot or the flag changed: a fresh set of tries
  if (active != this->active_) {
    this->active_ = active;
    this->tries_ = 0;
  }

  bool ok = true;
  for (size_t i = 0; i < count; i++)
    ok = ok && status[fields[i].field] == fields[i].value;
  if (ok) {
    this->tries_ = 0;
    return;
  }
  const uint32_t now = millis();
  if (this->tries_ != 0 && now - this->last_send_ < RESEND_MS)
    return;
  if (this->tries_ >= MAX_TRIES) {
    if (this->tries_ == MAX_TRIES) {
      this->tries_++;
      if (timer) {
        ESP_LOGW(TAG, "Main board does not follow the program (slot %d)", active + 1);
      } else {
        ESP_LOGW(TAG, "Main board does not clear the program flag");
      }
    }
    return;
  }
  this->tries_++;
  this->last_send_ = now;
  if (timer) {
    ESP_LOGI(TAG, "Slot %d: auto fields %u %u %u %u", active + 1, fields[1].value, fields[2].value,
             count > 3 ? fields[3].value : 0, count > 4 ? fields[4].value : 0);
  } else {
    ESP_LOGI(TAG, "No slot: program flag off");
  }
  this->parent_->set_fields(fields, count);
}

void JebaoProgram::dump_config() {
  ESP_LOGCONFIG(TAG, "Jebao program:\n  Slots: %u", static_cast<unsigned>(this->slots_.size()));
}

}  // namespace esphome::jebao

#endif  // USE_JEBAO_PROGRAM
