#pragma once

#include <deque>
#include <initializer_list>
#include <string>
#include <vector>

#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"

#include "gizwits.h"
#include "hub.h"

#ifdef USE_TIME
#include "esphome/components/time/real_time_clock.h"
#endif

namespace esphome::jebao {

/// The status (Gizwits P0) of the main board; its layout comes from the YAML.
using DoserStatus = std::vector<uint8_t>;
/// Longest status
static constexpr size_t DOSER_STATUS_MAX = 2048;
/// Longest frame taken from the MCU
static constexpr size_t DOSER_FRAME_MAX = DOSER_STATUS_MAX + 64;
/// A schedule: 24 slots of [hour, minute, ml (uint16 BE)]; an empty or 0 ml slot does not dose.
static constexpr uint16_t DOSER_SCHEDULE_SIZE = 96;
static constexpr uint8_t DOSER_SCHEDULE_SLOTS = 24;

/// Wi-Fi requests from the MCU (Gizwits commands)
static constexpr uint8_t DOSER_REQUEST_CONFIG = 0x09;
static constexpr uint8_t DOSER_REQUEST_RESET = 0x0B;

/// The ESP as the Gizwits Wi-Fi module of a main board (Gizwits serial protocol v4, UART 115200).
class JebaoDoser : public JebaoHub {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

#ifdef USE_TIME
  void set_time_id(time::RealTimeClock *time_id) { this->time_id_ = time_id; }
#endif
  void set_product_key(const char *key) { this->product_key_ = key; }
  /// Status size, its writable part (from byte 0), the bool/enum block at its start (read as one big-endian
  /// integer, bit offsets count from its LSB) and the number of writable attributes (one write flag each).
  void set_layout(uint16_t status_bytes, uint16_t writable_bytes, uint8_t bit_bytes, uint8_t attributes) {
    this->status_.assign(status_bytes, 0);
    this->write_base_.assign(writable_bytes, 0);
    this->bit_bytes_ = bit_bytes;
    this->flag_bytes_ = (attributes + 7) / 8;
  }
  /// Clock of the main board: date [year / 100, year % 100, month, day] and time [0, hour, minute, second].
  void set_clock(uint8_t date_attr, uint16_t date_byte, uint8_t time_attr, uint16_t time_byte) {
    this->clock_date_attr_ = date_attr;
    this->clock_date_byte_ = date_byte;
    this->clock_time_attr_ = time_attr;
    this->clock_time_byte_ = time_byte;
    this->has_clock_ = true;
  }
  uint16_t get_clock_date_byte() const { return this->clock_date_byte_; }
  uint16_t get_clock_time_byte() const { return this->clock_time_byte_; }
  /// Reboot after this many heartbeats or handshakes in a row without an answer (0 = no watchdog).
  void set_mcu_watchdog(uint8_t missed_polls) { this->watchdog_polls_ = missed_polls; }
#ifdef USE_UART_TX_BREAK
  /// Hold TX low for reset_time_ms instead; three resets without an answer reboot.
  void set_mcu_watchdog_reset(uint32_t reset_time_ms) { this->watchdog_reset_time_ = reset_time_ms; }
#endif

  bool has_status() const { return this->has_status_; }
  const DoserStatus &get_status() const { return this->status_; }
  /// Bits of the bool/enum block.
  uint32_t get_bits(uint8_t offset, uint8_t len) const;

  struct Dose {
    uint8_t hour;
    uint8_t minute;
    uint16_t ml;
  };
  /// Dosing slots with a volume of the schedule at this byte, by time of day.
  std::vector<Dose> get_schedule(uint16_t offset) const;

  /// Write one attribute: only its flag is set; the writable area is the latest status with the value patched in.
  void write_bits(uint8_t attr, uint8_t offset, uint8_t len, uint32_t value);
  void write_value(uint8_t attr, uint16_t offset, uint8_t value);
  void write_bytes(uint8_t attr, uint16_t offset, const uint8_t *data, uint8_t len);
  /// Set the MCU clock to the local time, as the app's Set Time: written once the time and the MCU link are there.
  void sync_clock();

  template<typename F> void add_on_status_callback(F &&func) { this->status_callbacks_.add(std::forward<F>(func)); }
  /// Called with DOSER_REQUEST_CONFIG (and the mode byte) or DOSER_REQUEST_RESET.
  template<typename F> void add_on_request_callback(F &&func) { this->request_callbacks_.add(std::forward<F>(func)); }

 protected:
  struct Request {
    uint8_t cmd;
    std::vector<uint8_t> payload;
  };

  void read_uart_();
  void handle_frame_(uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len);
  void handle_info_(const uint8_t *payload, size_t len);
  void handle_status_(const uint8_t *payload, size_t len);
  void handle_time_request_(uint8_t sn);
  void request_(uint8_t cmd, std::vector<uint8_t> payload);
  void send_next_();
  const char *pending_name_() const;
  void request_failed_(uint8_t cmd);
  /// True when it started a reset of the link.
  bool check_watchdog_();
  void send_frame_(uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len);
  void log_frame_(const char *dir, uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len);
  uint16_t wifi_status_(uint32_t now);
  bool time_valid_() const;
  void write_clock_();
  bool can_write_();
  /// Write payload: action, the flags of attrs, the write base.
  std::vector<uint8_t> new_write_(std::initializer_list<uint8_t> attrs) const;
  void send_write_(std::vector<uint8_t> payload);

  CallbackManager<void(const DoserStatus &)> status_callbacks_;
  CallbackManager<void(uint8_t, uint8_t)> request_callbacks_;
  DoserStatus status_;
  /// Writable area of the latest status with the writes sent since patched in; a new status replaces it.
  std::vector<uint8_t> write_base_;
  GizwitsDecoder decoder_{DOSER_FRAME_MAX};
  std::vector<uint8_t> tx_buf_;
  std::deque<Request> queue_;
  /// The request waiting for its reply
  Request pending_{};
  const char *product_key_{""};
  std::string model_;
  uint32_t pending_sent_{0};
  uint32_t last_info_{0};
  uint32_t last_heartbeat_{0};
  uint32_t last_wifi_{0};
  uint32_t last_rssi_{0};
  uint16_t clock_date_byte_{0};
  uint16_t clock_time_byte_{0};
  uint8_t clock_date_attr_{0};
  uint8_t clock_time_attr_{0};
  uint8_t bit_bytes_{0};
  uint8_t flag_bytes_{0};
  bool has_clock_{false};
  bool clock_pending_{false};
  bool rssi_known_{false};
  uint16_t sent_wifi_status_{0xFFFF};
  uint8_t rssi_level_{0};
  uint8_t pending_sn_{0};
  uint8_t pending_tries_{0};
  uint8_t sn_{0};
  uint8_t missed_heartbeats_{0};
  uint8_t watchdog_polls_{0};
  uint8_t polls_unanswered_{0};
#ifdef USE_UART_TX_BREAK
  uint32_t watchdog_reset_time_{0};
  uint32_t tx_break_start_{0};
  uint8_t watchdog_resets_{0};
  bool tx_break_active_{false};
#endif
  uint8_t last_mcu_cmd_{0};
  uint8_t last_mcu_sn_{0};
  bool has_pending_{false};
  bool info_ok_{false};
  bool key_ok_{false};
  /// Heartbeats answered: requests are sent only then
  bool link_ok_{false};
  bool has_status_{false};
  bool has_mcu_frame_{false};
#ifdef USE_TIME
  time::RealTimeClock *time_id_{nullptr};
#endif
};

}  // namespace esphome::jebao
