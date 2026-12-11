#pragma once

#include <deque>
#include <string>
#include <vector>

#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"

#include "gizwits_changes.h"
#include "gizwits_frame.h"
#include "hub.h"

#ifdef USE_TIME
#include "esphome/components/time/real_time_clock.h"
#endif

namespace esphome::jebao {

/// The status (Gizwits P0) of the main board; its layout comes from the YAML.
using GizwitsStatus = std::vector<uint8_t>;
/// Longest status
static constexpr size_t GIZWITS_STATUS_MAX = 2048;
/// Longest frame taken from the MCU
static constexpr size_t GIZWITS_FRAME_MAX = GIZWITS_STATUS_MAX + 64;

/// Wi-Fi requests from the MCU (Gizwits commands)
static constexpr uint8_t GIZWITS_REQUEST_CONFIG = 0x09;
static constexpr uint8_t GIZWITS_REQUEST_RESET = 0x0B;

/// The ESP as the Gizwits Wi-Fi module of a main board (Gizwits serial protocol v4, UART 115200).
class JebaoGizwits : public JebaoHub {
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
    this->writable_bytes_ = writable_bytes;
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
  /// Reboot after this many heartbeats or handshakes in a row without an answer (0 = no watchdog).
  void set_mcu_watchdog(uint8_t missed_polls) { this->watchdog_polls_ = missed_polls; }
#ifdef USE_UART_TX_BREAK
  /// Hold TX low for reset_time_ms instead; three resets without an answer reboot.
  void set_mcu_watchdog_reset(uint32_t reset_time_ms) { this->watchdog_reset_time_ = reset_time_ms; }
#endif

  /// Bits of the bool/enum block.
  uint32_t get_bits(uint8_t offset, uint8_t len) const;

  /// Write one attribute: only its flag is set; the writable area is the latest status with the open changes. A bool
  /// set to 0 stops something: it is accepted and kept while the link is down, other changes are dropped then.
  void write_bits(uint8_t attr, uint8_t offset, uint8_t len, uint32_t value);
  void write_value(uint8_t attr, uint16_t offset, uint8_t value);
  void write_bytes(uint8_t attr, uint16_t offset, const uint8_t *data, uint8_t len);
  /// Set the MCU clock to the local time, as the app's Set Time: written once the time and the MCU link are there.
  void sync_clock();

  template<typename F> void add_on_status_callback(F &&func) { this->status_callbacks_.add(std::forward<F>(func)); }
  /// Called with GIZWITS_REQUEST_CONFIG or GIZWITS_REQUEST_RESET.
  template<typename F> void add_on_request_callback(F &&func) { this->request_callbacks_.add(std::forward<F>(func)); }

 protected:
  static constexpr int16_t WRITE_NONE = -1;
  static constexpr int16_t WRITE_CLOCK = -2;
  struct Request {
    uint8_t cmd;
    std::vector<uint8_t> payload;
  };

  void read_uart_();
  void handle_frame_(uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len);
  void handle_info_(const uint8_t *payload);
  void handle_status_(const uint8_t *payload, size_t len);
  void handle_time_request_(uint8_t sn);
  /// The reply to the pending request is complete; a broken one leaves it to be sent again.
  bool reply_ok_(const uint8_t *payload, size_t len) const;
  void request_(uint8_t cmd, std::vector<uint8_t> payload);
  /// The next queued request, else the next write.
  void send_next_();
  void send_pending_();
  const char *pending_name_() const;
  void request_failed_();
  /// Start again with the handshake: nothing but a switch-off is written before a new status.
  void restart_link_();
  void show_status_() { this->status_callbacks_.call(this->status_); }
  /// True when it started a reset of the link.
  bool check_watchdog_();
  void send_frame_(uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len);
  void log_frame_(const char *dir, uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len);
  uint16_t wifi_status_(uint32_t now);
  bool time_valid_() const;
  /// Puts the clock write into pending_.
  void write_clock_();
  bool can_write_(bool off);
  /// pending_ as a write of attr (WRITE_CLOCK: no flag set): action, flags, writable area with the open changes.
  void new_write_(int16_t attr);
  /// The board may hold other values than the last status: ask, nothing is written before the answer.
  void read_status_();

  CallbackManager<void(const GizwitsStatus &)> status_callbacks_;
  CallbackManager<void(uint8_t)> request_callbacks_;
  GizwitsStatus status_;
  GizwitsChanges changes_;
  GizwitsDecoder decoder_{GIZWITS_FRAME_MAX};
  std::vector<uint8_t> tx_buf_;
  std::deque<Request> queue_;
  /// The request waiting for its reply
  Request pending_{};
  const char *product_key_{""};
  std::string model_;
  uint32_t pending_sent_{0};
  uint32_t pending_timeout_{0};
  uint32_t last_rx_{0};
  uint32_t last_clock_{0};
  uint32_t last_info_{0};
  uint32_t last_heartbeat_{0};
  uint32_t last_wifi_{0};
  uint32_t last_rssi_{0};
  uint16_t writable_bytes_{0};
  uint16_t clock_date_byte_{0};
  uint16_t clock_time_byte_{0};
  uint8_t clock_date_attr_{0};
  uint8_t clock_time_attr_{0};
  uint8_t bit_bytes_{0};
  uint8_t flag_bytes_{0};
  bool has_clock_{false};
  bool clock_pending_{false};
  /// The clock write failed: the next one waits CLOCK_RETRY_MS
  bool clock_failed_{false};
  bool rssi_known_{false};
  uint16_t sent_wifi_status_{0xFFFF};
  uint8_t rssi_level_{0};
  uint8_t pending_sn_{0};
  uint8_t pending_tries_{0};
  /// Attribute of the pending write, WRITE_CLOCK for the clock or WRITE_NONE for another request
  int16_t pending_attr_{WRITE_NONE};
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
  uint8_t last_report_sn_{0};
  uint32_t last_report_{0};
  bool has_pending_{false};
  bool info_ok_{false};
  bool key_ok_{false};
  /// A status arrived since the last handshake: the base of every write
  bool status_current_{false};
  bool has_status_{false};
  bool has_mcu_frame_{false};
#ifdef USE_TIME
  time::RealTimeClock *time_id_{nullptr};
#endif
};

}  // namespace esphome::jebao
