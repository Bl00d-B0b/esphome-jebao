#pragma once

#include <array>
#include <deque>
#include <initializer_list>
#include <string>
#include <vector>

#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"

#include "hub.h"

#ifdef USE_TIME
#include "esphome/components/time/real_time_clock.h"
#endif

namespace esphome::jebao {

/// MD-4 doser: Gizwits P0 status, 792 bytes (schema 1aa33c38ba9d4b78a9e7796705b2fad7).
static constexpr size_t DOSER_P0_SIZE = 792;
/// Writable area: bytes 0-788 (attributes 0-38).
static constexpr size_t DOSER_WRITABLE_SIZE = 789;
static constexpr size_t DOSER_FLAG_BYTES = 5;
using DoserStatus = std::array<uint8_t, DOSER_P0_SIZE>;

/// Attribute ids (schema order; also the write flag bit) used in C++; the platforms pass the others from Python.
/// The bool/enum block, bytes 0-2, is read as one big-endian integer; bit offsets count from its LSB.
enum DoserAttr : uint8_t {
  DOSER_ATTR_CALSET = 18,  // bits 18-20, channel 1-8 as 0-7
  DOSER_ATTR_YMD = 37,
  DOSER_ATTR_HMS = 38,
};
static constexpr uint8_t DOSER_CALSET_BITS = 3;
static constexpr uint16_t DOSER_BYTE_CALIB = 12;
/// CHnSWTime: 24 slots of [hour, minute, ml (uint16 BE)]; an empty or 0 ml slot does not dose.
static constexpr uint16_t DOSER_BYTE_SCHEDULE_1 = 13;
static constexpr uint16_t DOSER_SCHEDULE_SIZE = 96;
static constexpr uint8_t DOSER_SCHEDULE_SLOTS = 24;
static constexpr uint16_t DOSER_BYTE_YMD = 781;
static constexpr uint16_t DOSER_BYTE_HMS = 785;
static constexpr uint16_t DOSER_BYTE_TIME1 = 789;
static constexpr uint16_t DOSER_BYTE_OPEN_CIRCUIT = 790;

/// Wi-Fi requests from the MCU (Gizwits commands)
static constexpr uint8_t DOSER_REQUEST_CONFIG = 0x09;
static constexpr uint8_t DOSER_REQUEST_RESET = 0x0B;

/// The ESP as the Gizwits Wi-Fi module of the MD-4 main board (Gizwits serial protocol v4, UART 115200).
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

  bool has_status() const { return this->has_status_; }
  const DoserStatus &get_status() const { return this->status_; }
  /// Bits of the bool/enum block.
  uint32_t get_bits(uint8_t offset, uint8_t len) const;

  struct Dose {
    uint8_t hour;
    uint8_t minute;
    uint16_t ml;
  };
  /// Dosing slots of channel 1-8 with a volume, by time of day.
  std::vector<Dose> get_schedule(uint8_t channel) const;

  /// Write one attribute: only its flag is set; the writable area is the latest status with the value patched in.
  void write_bits(uint8_t attr, uint8_t offset, uint8_t len, uint32_t value);
  void write_value(uint8_t attr, uint16_t offset, uint8_t value);
  /// Set the MCU clock to the local time (YMDData + HMSData), as the app's Set Time.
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
  void handle_status_(const uint8_t *data);
  void handle_time_request_(uint8_t sn);
  void request_(uint8_t cmd, std::vector<uint8_t> payload);
  void send_next_();
  void request_failed_(uint8_t cmd);
  void send_frame_(uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len);
  uint16_t wifi_status_() const;
  bool time_valid_() const;
  void check_clock_();
  bool can_write_();
  /// Write payload: action, the flags of attrs, the write base.
  std::vector<uint8_t> new_write_(std::initializer_list<uint8_t> attrs) const;
  void send_write_(std::vector<uint8_t> payload);

  CallbackManager<void(const DoserStatus &)> status_callbacks_;
  CallbackManager<void(uint8_t, uint8_t)> request_callbacks_;
  DoserStatus status_{};
  /// Writable area of the latest status with the writes sent since patched in; a new status replaces it.
  std::array<uint8_t, DOSER_WRITABLE_SIZE> write_base_{};
  std::vector<uint8_t> rx_buf_;
  std::deque<Request> queue_;
  /// The request waiting for its reply
  Request pending_{};
  const char *product_key_{""};
  std::string model_;
  uint32_t pending_sent_{0};
  uint32_t last_info_{0};
  uint32_t last_heartbeat_{0};
  uint32_t last_wifi_{0};
  uint32_t last_clock_check_{0};
  /// Clock sync state: done since boot, local UTC offset (minutes) of the last sync, day of the 03:00 sync
  int32_t clock_offset_{0};
  uint16_t clock_daily_day_{0};
  bool clock_synced_{false};
  uint16_t sent_wifi_status_{0xFFFF};
  uint16_t rx_need_{0};
  uint8_t pending_sn_{0};
  uint8_t pending_tries_{0};
  uint8_t sn_{0};
  uint8_t missed_heartbeats_{0};
  uint8_t last_mcu_cmd_{0};
  uint8_t last_mcu_sn_{0};
  bool has_pending_{false};
  bool rx_escape_{false};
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
