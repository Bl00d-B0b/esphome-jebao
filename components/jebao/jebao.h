#pragma once

#include <array>
#include <initializer_list>
#include <string>

#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"

#include "hub.h"

#ifdef USE_TIME
#include "esphome/components/time/real_time_clock.h"
#endif

namespace esphome::jebao {

/// Data byte index in the status frame (command 01). The set frame (command 02) is the same block without
/// the error byte, so fields after it move down by one there.
enum StatusField : uint8_t {
  FIELD_POWER = 1,
  FIELD_MODE = 2,
  FIELD_FLOW = 3,
  FIELD_FREQUENCY = 4,
  FIELD_FEED_TIME = 5,
  FIELD_LINKAGE = 6,
  FIELD_WAVE = 7,
  FIELD_ERROR = 8,
  FIELD_FEED = 9,
  FIELD_PROGRAM = 10,
  FIELD_AUTO_MODE = 11,
  FIELD_AUTO_FLOW = 12,
  FIELD_AUTO_FREQUENCY = 13,
  FIELD_AUTO_WAVE = 14,
};

/// Fault bits of the error byte the stock firmware reads (0-5); bits 6-7 are dropped.
static constexpr uint8_t ERROR_MASK = 0x3F;

/// Auto mode values (status field 11)
static constexpr uint8_t AUTO_MODE_STOP = 0;
static constexpr uint8_t AUTO_MODE_FEED = 5;

static constexpr size_t STATUS_SIZE = 16;
static constexpr size_t SET_SIZE = 15;
using StatusBlock = std::array<uint8_t, STATUS_SIZE>;

/// MDP return pump: status frame `01 SwitchON FeedSwitch Motor_Speed FeedTime faults TimerON AutoMode AutoGears xx`
/// (last byte unused, as MOW status 15), set frame the same without the fault and last byte, ending in 00.
enum MdpField : uint8_t {
  MDP_FIELD_POWER = 1,
  MDP_FIELD_FEED = 2,
  MDP_FIELD_SPEED = 3,
  MDP_FIELD_FEED_TIME = 4,
  MDP_FIELD_ERROR = 5,
  MDP_FIELD_PROGRAM = 6,
  MDP_FIELD_AUTO_MODE = 7,
  MDP_FIELD_AUTO_GEARS = 8,
};
static constexpr size_t MDP_STATUS_SIZE = 10;
/// MDP AutoMode values: 0 stop, 1 auto (runs at AutoGears), 2 feed (paused)
static constexpr uint8_t MDP_AUTO_MODE_AUTO = 1;

struct FieldValue {
  uint8_t field;
  uint8_t value;
};

/// MOW wavemaker and MDP return pump hub: the F5 0A link to the main board.
class Jebao : public JebaoHub {
 public:
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  /// MDP return pump: its status layout, time frame and model answer.
  void set_mdp() {
    this->mdp_ = true;
    this->status_size_ = MDP_STATUS_SIZE;
    this->error_field_ = MDP_FIELD_ERROR;
  }
  bool is_mdp() const { return this->mdp_; }
  /// A program on the ESP owns the program flag (TimerON). MDP without one: every set frame sends it as 0.
  void set_program() { this->program_ = true; }
  uint8_t get_error_field() const { return this->error_field_; }

#ifdef USE_TIME
  void set_time_id(time::RealTimeClock *time_id) { this->time_id_ = time_id; }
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
  std::array<uint8_t, SET_SIZE> set_block_{};
  size_t set_size_{SET_SIZE};
  size_t status_size_{STATUS_SIZE};
  uint8_t error_field_{FIELD_ERROR};
  bool mdp_{false};
  bool program_{false};
  std::array<uint8_t, 40> rx_buf_{};
  size_t rx_len_{0};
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
  /// A set frame was acked; the next status carries its values. Until then further changes start from set_block_.
  bool set_acked_{false};
#ifdef USE_TIME
  time::RealTimeClock *time_id_{nullptr};
  uint32_t last_clock_{0};
  uint32_t clock_round_{0};
  uint8_t clock_frames_{0};
  bool clock_started_{false};
#endif
};

}  // namespace esphome::jebao
