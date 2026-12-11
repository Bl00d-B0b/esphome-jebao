#pragma once
// Just enough of ESPHome to run the hubs on a PC: a clock the test sets and a UART it reads and fills.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#define USE_API
#define USE_TIME
#define USE_UART_TX_BREAK
#define USE_WIFI
#define ESPHOME_LOG_LEVEL_VERBOSE 6
#define ESPHOME_LOG_LEVEL 6
#define YESNO(b) ((b) ? "YES" : "NO")

namespace esphome {

namespace stub {
inline uint32_t now = 1;
inline int reboots = 0;
inline bool api_connected = false;
template<typename... Args> void log(const char *tag, const char *format, Args... args) {
  char line[512];
  // the format is checked by the firmware build
  auto print = &std::snprintf;
  print(line, sizeof(line), format, args...);
  (void) tag;
}
}  // namespace stub

inline uint32_t millis() { return stub::now; }

struct Application {
  void safe_reboot() { stub::reboots++; }
};
inline Application App;

namespace setup_priority {
static constexpr float DATA = 600.0f;
}

class Component {
 public:
  virtual ~Component() = default;
  virtual void setup() {}
  virtual void loop() {}
  virtual void dump_config() {}
  virtual float get_setup_priority() const { return 0.0f; }
};

template<typename T> class CallbackManager;
template<typename... Ts> class CallbackManager<void(Ts...)> {
 public:
  template<typename F> void add(F &&func) { this->callbacks_.push_back(std::forward<F>(func)); }
  void call(Ts... args) {
    for (auto &func : this->callbacks_)
      func(args...);
  }

 protected:
  std::vector<std::function<void(Ts...)>> callbacks_;
};

constexpr size_t format_hex_pretty_size(size_t bytes) { return bytes * 3; }
template<size_t N> char *format_hex_pretty_to(char (&out)[N], const uint8_t *data, size_t len, char separator) {
  out[0] = 0;
  for (size_t i = 0; i < len && i * 3 + 3 <= N; i++)
    std::snprintf(out + i * 3, N - i * 3, i + 1 < len ? "%02X%c" : "%02X", data[i], separator);
  return out;
}

struct ESPTime {
  uint8_t second, minute, hour, day_of_month, month;
  uint16_t year;
  time_t timestamp;
  bool is_valid() const { return this->year >= 2019; }
};

namespace uart {
class UARTComponent {
 public:
  bool set_tx_break(bool on) {
    this->tx_break = on;
    return true;
  }
  std::deque<uint8_t> rx;
  std::vector<uint8_t> tx;
  bool tx_break{false};
  /// Bytes written while TX was held low
  size_t sent_in_break{0};
};

class UARTDevice {
 public:
  void set_uart_parent(UARTComponent *parent) { this->parent_ = parent; }
  size_t available() { return this->parent_->rx.size(); }
  bool read_byte(uint8_t *byte) {
    if (this->parent_->rx.empty())
      return false;
    *byte = this->parent_->rx.front();
    this->parent_->rx.pop_front();
    return true;
  }
  void write_array(const uint8_t *data, size_t len) {
    if (this->parent_->tx_break)
      this->parent_->sent_in_break += len;
    this->parent_->tx.insert(this->parent_->tx.end(), data, data + len);
  }
  void write_array(const std::vector<uint8_t> &data) { this->write_array(data.data(), data.size()); }
  void write_byte(uint8_t byte) { this->write_array(&byte, 1); }

 protected:
  UARTComponent *parent_{nullptr};
};
}  // namespace uart

namespace time {
class RealTimeClock {
 public:
  ESPTime now() const { return this->value; }
  ESPTime value{};
};
}  // namespace time

namespace wifi {
struct WiFiComponent {
  bool is_connected() const { return true; }
  int wifi_rssi() const { return -60; }
};
inline WiFiComponent wifi_component;
inline WiFiComponent *global_wifi_component = &wifi_component;
}  // namespace wifi

namespace api {
struct APIServer {
  bool is_connected() const { return stub::api_connected; }
};
inline APIServer api_server;
inline APIServer *global_api_server = &api_server;
}  // namespace api

}  // namespace esphome

#define ESP_LOGV(...) ::esphome::stub::log(__VA_ARGS__)
#define ESP_LOGD(...) ::esphome::stub::log(__VA_ARGS__)
#define ESP_LOGI(...) ::esphome::stub::log(__VA_ARGS__)
#define ESP_LOGW(...) ::esphome::stub::log(__VA_ARGS__)
#define ESP_LOGE(...) ::esphome::stub::log(__VA_ARGS__)
#define ESP_LOGCONFIG(...) ::esphome::stub::log(__VA_ARGS__)
