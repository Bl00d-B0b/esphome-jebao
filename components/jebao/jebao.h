#pragma once

#include <array>
#include <initializer_list>
#include <string>

#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"

#include "frame.h"
#include "hub.h"

#ifdef USE_TIME
#include "esphome/components/time/real_time_clock.h"
#endif

namespace esphome::jebao {

struct FieldValue {
  uint8_t field;
  uint8_t value;
};

/// Owner of the program fields: writes them into every set frame.
class ProgramOwner {
 public:
  virtual void apply_program(StatusBlock &image) = 0;
};

/// A state byte of the time frame (04 h m s b1 b2 b3): its position (1-3, 0 = not sent) and its two values.
struct ClockState {
  uint8_t byte;
  uint8_t on;
  uint8_t off;
};

/// Pump hub: the F5 0A link to the main board. The configuration gives the status layout.
class Jebao : public JebaoHub {
 public:
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_layout(uint8_t fields, uint8_t error_field, uint8_t program_field) {
    this->layout_ = {fields, error_field, program_field};
  }
  const Layout &get_layout() const { return this->layout_; }
  /// A program on the ESP owns the program fields. Without one every set frame sends the program flag as 0.
  void set_program(ProgramOwner *program) { this->program_ = program; }

#ifdef USE_TIME
  void set_time_id(time::RealTimeClock *time_id) { this->time_id_ = time_id; }
  /// Wi-Fi state in the time frame: on while connected to the router.
  void set_clock_wifi(uint8_t byte, uint8_t on, uint8_t off) { this->clock_wifi_ = {byte, on, off}; }
  /// API state in the time frame: on while a client (Home Assistant) is connected.
  void set_clock_api(uint8_t byte, uint8_t on, uint8_t off) { this->clock_api_ = {byte, on, off}; }
#endif
  /// Change one status field: sends the last status as a set frame with this field changed.
  void set_field(uint8_t field, uint8_t value) { this->set_fields({{field, value}}); }
  /// Change several status fields in one set frame.
  void set_fields(std::initializer_list<FieldValue> changes) { this->set_fields(changes.begin(), changes.size()); }
  void set_fields(const FieldValue *changes, size_t count);
  /// Reboot after this many status polls in a row without an answer (0 = no watchdog).
  void set_mcu_watchdog(uint8_t missed_polls) { this->watchdog_polls_ = missed_polls; }
#ifdef USE_UART_TX_BREAK
  /// Instead of rebooting, hold TX low for reset_time_ms; reboot after three resets without an answer.
  void set_mcu_watchdog_reset(uint32_t reset_time_ms) { this->watchdog_reset_time_ = reset_time_ms; }
#endif
  bool has_status() const { return this->has_status_; }
  const StatusBlock &get_status() const { return this->status_; }

  /// Called with the status block whenever it changes, and for the first status.
  template<typename F> void add_on_status_callback(F &&func) { this->status_callbacks_.add(std::forward<F>(func)); }

 protected:
  void handle_frame_(const uint8_t *data, size_t len);
  void handle_status_(const uint8_t *data, size_t len);
  void handle_model_(const uint8_t *data, size_t len);
  void handle_model_raw_(const uint8_t *data, size_t len);
  void handle_request_(uint8_t request);
  void send_frame_(const uint8_t *data, size_t len);
  void send_set_();
#ifdef USE_TIME
  void send_clock_();
#endif
  void check_watchdog_(uint32_t now);

  CallbackManager<void(const StatusBlock &)> status_callbacks_;
  StatusBlock status_{};
  /// Values of the changes not confirmed by a status yet; changed_ has a bit per changed field. Every set frame
  /// is the latest status with these changes.
  StatusBlock pending_{};
  uint32_t changed_{0};
  Layout layout_{0, 0, 0};
  ProgramOwner *program_{nullptr};
  std::array<uint8_t, 40> rx_buf_{};
  size_t rx_len_{0};
  uint32_t last_rx_{0};
  std::string model_;
  uint32_t last_poll_{0};
  uint32_t first_status_{0};
  uint32_t set_sent_{0};
  uint32_t model_sent_{0};
  uint8_t set_tries_{0};
  uint8_t model_tries_{0};
  /// Status polls sent since the last status frame
  uint8_t polls_unanswered_{0};
  uint8_t watchdog_polls_{0};
#ifdef USE_UART_TX_BREAK
  uint32_t watchdog_reset_time_{0};
  uint32_t tx_break_start_{0};
  uint8_t watchdog_resets_{0};
  bool tx_break_active_{false};
#endif
  bool has_status_{false};
  bool filler_warned_{false};
  /// A set frame waits for its ack.
  bool set_waiting_{false};
  /// A set frame was acked; the next status carries its values. Until then further changes add to changed_.
  bool set_acked_{false};
#ifdef USE_TIME
  time::RealTimeClock *time_id_{nullptr};
  ClockState clock_wifi_{0, 3, 2};
  ClockState clock_api_{0, 1, 0};
  uint32_t last_clock_{0};
  uint32_t clock_round_{0};
  uint8_t clock_frames_{0};
  bool clock_started_{false};
#endif
};

}  // namespace esphome::jebao
