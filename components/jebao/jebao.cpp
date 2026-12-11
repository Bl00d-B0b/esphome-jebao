#include "jebao.h"

#include <cstdio>
#include <cstring>

#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#ifdef USE_WIFI
#include "esphome/components/wifi/wifi_component.h"
#endif
#ifdef USE_API
#include "esphome/components/api/api_server.h"
#endif

namespace esphome::jebao {

static const char *const TAG = "jebao";

static constexpr uint8_t HEADER_1 = 0xF5;
static constexpr uint8_t HEADER_2 = 0x0A;
static constexpr uint8_t CMD_STATUS = 0x01;
static constexpr uint8_t CMD_SET = 0x02;
static constexpr uint8_t CMD_MODEL = 0x03;
static constexpr uint8_t CMD_CLOCK = 0x04;
static constexpr uint8_t CMD_REQUEST = 0x05;

// Status poll 01 00; the main board answers with a status frame
static constexpr uint32_t POLL_INTERVAL_MS = 1500;
#ifdef USE_UART_TX_BREAK
// mcu_watchdog action reset reboots when this many resets in a row brought no status
static constexpr uint8_t MAX_UNANSWERED_RESETS = 3;
#endif
// The set ack comes 0.1-1 s after the set frame
static constexpr uint32_t SET_ACK_TIMEOUT_MS = 1000;
static constexpr uint8_t SET_MAX_TRIES = 3;
// Stock asks for the model about 4 s after boot; we retry until a valid answer
static constexpr uint32_t MODEL_DELAY_MS = 4000;
static constexpr uint32_t MODEL_RETRY_MS = 30000;
static constexpr uint8_t MODEL_FAST_TRIES = 10;
static constexpr uint32_t MODEL_SLOW_RETRY_MS = 300000;
// Stock sends the clock every 30 s, up to three times one second apart until the 04 ack
static constexpr uint32_t CLOCK_ROUND_MS = 30000;
static constexpr uint32_t CLOCK_FRAME_MS = 1000;
static constexpr uint8_t CLOCK_FRAMES = 3;

void Jebao::loop() {
  uint8_t byte;
  while (this->available() && this->read_byte(&byte)) {
    if (this->rx_len_ == 0 && byte != HEADER_1)
      continue;
    if (this->rx_len_ == 1 && byte != HEADER_2) {
      this->rx_len_ = byte == HEADER_1 ? 1 : 0;
      continue;
    }
    // len counts itself, the data and the sum; at least one data byte
    if (this->rx_len_ == 2 && (byte < 3 || byte > this->rx_buf_.size() - 2)) {
      ESP_LOGV(TAG, "Bad length %u", byte);
      this->rx_len_ = byte == HEADER_1 ? 1 : 0;
      continue;
    }
    this->rx_buf_[this->rx_len_++] = byte;
    if (this->rx_len_ < 3 || this->rx_len_ < 2u + this->rx_buf_[2])
      continue;
    const uint8_t len = this->rx_buf_[2];
    uint8_t sum = 0;
    for (size_t i = 2; i < 2u + len - 1; i++)
      sum += this->rx_buf_[i];
    const uint8_t expected = this->rx_buf_[2 + len - 1];
    if (sum != expected) {
      ESP_LOGW(TAG, "Bad checksum 0x%02X, expected 0x%02X", sum, expected);
    } else {
      this->handle_frame_(&this->rx_buf_[3], len - 2);
    }
    this->rx_len_ = 0;
  }

  const uint32_t now = millis();
#ifdef USE_UART_TX_BREAK
  if (this->tx_break_active_) {
    if (now - this->tx_break_start_ < this->watchdog_reset_time_)
      return;
    this->tx_break_active_ = false;
    this->parent_->set_tx_break(false);
  }
#endif

  if (now - this->last_poll_ >= POLL_INTERVAL_MS) {
    this->check_watchdog_(now);
    const uint8_t poll[] = {CMD_STATUS, 0x00};
    this->send_frame_(poll, sizeof(poll));
    this->last_poll_ = now;
    if (this->polls_unanswered_ < 255)
      this->polls_unanswered_++;
  }

  if (this->set_waiting_ && now - this->set_sent_ > SET_ACK_TIMEOUT_MS) {
    if (this->set_tries_ < SET_MAX_TRIES) {
      ESP_LOGD(TAG, "No set ack, resending");
      this->send_set_();
    } else {
      ESP_LOGW(TAG, "No set ack after %u tries, dropped", SET_MAX_TRIES);
      this->set_waiting_ = false;
    }
  }

  if (this->has_status_ && this->model_.empty() && now - this->first_status_ >= MODEL_DELAY_MS &&
      (this->model_tries_ == 0 ||
       now - this->model_sent_ >= (this->model_tries_ < MODEL_FAST_TRIES ? MODEL_RETRY_MS : MODEL_SLOW_RETRY_MS))) {
    if (this->model_tries_ == MODEL_FAST_TRIES)
      ESP_LOGW(TAG, "No model answer after %u queries", MODEL_FAST_TRIES);
    const uint8_t query[] = {CMD_MODEL, 0x00};
    this->send_frame_(query, sizeof(query));
    this->model_sent_ = now;
    if (this->model_tries_ < 255)
      this->model_tries_++;
  }

#ifdef USE_TIME
  if (this->time_id_ != nullptr && this->has_status_) {
    if (this->clock_frames_ > 0) {
      if (now - this->last_clock_ >= CLOCK_FRAME_MS) {
        this->send_clock_();
        this->last_clock_ = now;
        this->clock_frames_--;
      }
    } else if ((!this->clock_started_ || now - this->clock_round_ >= CLOCK_ROUND_MS) &&
               this->time_id_->now().is_valid()) {
      this->clock_started_ = true;
      this->clock_round_ = now;
      this->send_clock_();
      this->last_clock_ = now;
      this->clock_frames_ = CLOCK_FRAMES - 1;
    }
  }
#endif
}

void Jebao::check_watchdog_(uint32_t now) {
  // armed after the first status, as on Tuya after the first heartbeat answer
  if (this->watchdog_polls_ == 0 || !this->has_status_ || this->polls_unanswered_ < this->watchdog_polls_)
    return;
  ESP_LOGE(TAG, "No status for %u polls", this->polls_unanswered_);
#ifdef USE_UART_TX_BREAK
  if (this->watchdog_reset_time_ != 0) {
    if (this->watchdog_resets_ < MAX_UNANSWERED_RESETS && this->parent_->set_tx_break(true)) {
      this->watchdog_resets_++;
      this->tx_break_active_ = true;
      this->tx_break_start_ = now;
      this->polls_unanswered_ = 0;
      ESP_LOGW(TAG, "Resetting the main board link (%u of %u)", this->watchdog_resets_, MAX_UNANSWERED_RESETS);
      return;
    }
    if (this->watchdog_resets_ == 0) {
      ESP_LOGE(TAG, "TX break not available, rebooting");
    } else {
      ESP_LOGE(TAG, "Resets did not help, rebooting");
    }
    App.safe_reboot();
    return;
  }
#endif
  ESP_LOGE(TAG, "Rebooting");
  App.safe_reboot();
}

void Jebao::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Jebao (%s):\n"
                "  Model: %s",
                this->mdp_ ? "mdp" : "mow", this->model_.empty() ? "unknown" : this->model_.c_str());
  if (this->watchdog_polls_ != 0) {
    const char *action = "reboot";
#ifdef USE_UART_TX_BREAK
    if (this->watchdog_reset_time_ != 0)
      action = "reset";
#endif
    ESP_LOGCONFIG(TAG, "  MCU watchdog: %s after %u missed polls", action, this->watchdog_polls_);
  }
#ifdef USE_TIME
  ESP_LOGCONFIG(TAG, "  Clock sync: %s", YESNO(this->time_id_ != nullptr));
#endif
}

void Jebao::handle_frame_(const uint8_t *data, size_t len) {
  char hex[format_hex_pretty_size(40)];
  ESP_LOGV(TAG, "RX %s", format_hex_pretty_to(hex, data, len, ' '));
  switch (data[0]) {
    case CMD_STATUS:
      // MDP: 01 + 8 bytes (stock firmware) or 01 + 9 (live, last byte unused)
      if (len == this->status_size_ || (this->mdp_ && len == this->status_size_ - 1)) {
        this->handle_status_(data, len);
        return;
      }
      break;
    case CMD_SET:
      if (len == 2 && data[1] == 0x00) {
        if (this->set_waiting_) {
          this->set_waiting_ = false;
          this->set_acked_ = true;
        }
        return;
      }
      break;
    case CMD_MODEL:
      // 00 01, then the model name in ASCII
      if (len > 3 && data[1] == 0x00 && data[2] == 0x01) {
        this->handle_model_(data + 3, len - 3);
        return;
      }
      // MDP: any other answer format is shown as received
      if (this->mdp_ && len > 1) {
        this->handle_model_raw_(data + 1, len - 1);
        return;
      }
      break;
    case CMD_CLOCK:
#ifdef USE_TIME
      // ack of the time frame: no more repeats this round
      this->clock_frames_ = 0;
#endif
      return;
    case CMD_REQUEST:
      if (len >= 2) {
        this->handle_request_(data[1]);
        return;
      }
      break;
    default:
      break;
  }
  ESP_LOGD(TAG, "Unknown frame: %s", format_hex_pretty_to(hex, data, len, ' '));
}

void Jebao::handle_status_(const uint8_t *data, size_t len) {
  if (!this->has_status_)
    this->first_status_ = millis();
  this->polls_unanswered_ = 0;
#ifdef USE_UART_TX_BREAK
  this->watchdog_resets_ = 0;
#endif
  // The status after a set ack carries the new values
  this->set_acked_ = false;

  StatusBlock status{};
  std::memcpy(status.data(), data, len);
  // The last byte is a filler the stock firmware never reads (always 00): another value means another main board
  const size_t filler = this->status_size_ - 1;
  if (len > filler && status[filler] != 0) {
    if (!this->filler_warned_) {
      this->filler_warned_ = true;
      char hex[format_hex_pretty_size(STATUS_SIZE)];
      ESP_LOGW(TAG, "Status filler byte is not 00: %s", format_hex_pretty_to(hex, data, len, ' '));
    }
    status[filler] = 0;
  }
  // bits 6-7 dropped as stock
  status[this->error_field_] &= ERROR_MASK;
  if (this->has_status_ && status == this->status_)
    return;
  this->status_ = status;
  this->has_status_ = true;
  const auto &s = this->status_;
  if (this->mdp_) {
    ESP_LOGD(TAG, "Status: power %u, feed %u, speed %u, feed time %u, error 0x%02X, program %u, auto %u/%u",
             s[MDP_FIELD_POWER], s[MDP_FIELD_FEED], s[MDP_FIELD_SPEED], s[MDP_FIELD_FEED_TIME], s[MDP_FIELD_ERROR],
             s[MDP_FIELD_PROGRAM], s[MDP_FIELD_AUTO_MODE], s[MDP_FIELD_AUTO_GEARS]);
    this->status_callbacks_.call(this->status_);
    return;
  }
  ESP_LOGD(TAG,
           "Status: power %u, mode %u, flow %u, frequency %u, feed time %u, linkage %u, wave %u, error 0x%02X, "
           "feed %u, program %u, auto %u/%u/%u/%u",
           s[FIELD_POWER], s[FIELD_MODE], s[FIELD_FLOW], s[FIELD_FREQUENCY], s[FIELD_FEED_TIME], s[FIELD_LINKAGE],
           s[FIELD_WAVE], s[FIELD_ERROR], s[FIELD_FEED], s[FIELD_PROGRAM], s[FIELD_AUTO_MODE], s[FIELD_AUTO_FLOW],
           s[FIELD_AUTO_FREQUENCY], s[FIELD_AUTO_WAVE]);
  this->status_callbacks_.call(this->status_);
}

void Jebao::handle_model_(const uint8_t *name, size_t len) {
  // strip NULs and spaces at both ends; printable ASCII only
  while (len > 0 && (name[0] == 0x00 || name[0] == ' ')) {
    name++;
    len--;
  }
  while (len > 0 && (name[len - 1] == 0x00 || name[len - 1] == ' '))
    len--;
  for (size_t i = 0; i < len; i++) {
    if (name[i] < 0x20 || name[i] > 0x7E) {
      ESP_LOGW(TAG, "Model answer is not ASCII, ignored");
      return;
    }
  }
  if (len == 0 || !this->model_.empty())
    return;
  this->model_.assign(reinterpret_cast<const char *>(name), len);
  ESP_LOGI(TAG, "Model: %s", this->model_.c_str());
  this->model_callbacks_.call(this->model_);
}

void Jebao::handle_model_raw_(const uint8_t *data, size_t len) {
  if (!this->model_.empty())
    return;
  // printable ASCII as is, anything else as \xNN; NULs at both ends dropped
  while (len > 0 && data[0] == 0x00) {
    data++;
    len--;
  }
  while (len > 0 && data[len - 1] == 0x00)
    len--;
  if (len == 0)
    return;
  std::string text;
  char esc[5];
  for (size_t i = 0; i < len; i++) {
    if (data[i] >= 0x20 && data[i] <= 0x7E) {
      text += static_cast<char>(data[i]);
    } else {
      snprintf(esc, sizeof(esc), "\\x%02X", data[i]);
      text += esc;
    }
  }
  this->model_ = text;
  ESP_LOGI(TAG, "Model: %s", this->model_.c_str());
  this->model_callbacks_.call(this->model_);
}

void Jebao::handle_request_(uint8_t request) {
  const uint8_t ack[] = {CMD_REQUEST, 0x00};
  this->send_frame_(ack, sizeof(ack));
  // Stock resets Wi-Fi on request 2; here it is only acked and logged
  ESP_LOGI(TAG, "Keypad request %u", request);
}

void Jebao::set_fields(const FieldValue *changes, size_t count) {
  if (!this->has_status_) {
    ESP_LOGW(TAG, "No status from the main board yet, change dropped");
    return;
  }
  // The set frame is the status without the error byte and the unused last byte, ending in 00
  const uint8_t err = this->error_field_;
  const size_t last_field = this->status_size_ - 2;
  // Start from the last status unless an earlier change is not in a status yet
  if (!this->set_waiting_ && !this->set_acked_) {
    this->set_block_[0] = CMD_SET;
    size_t n = 1;
    for (size_t field = 1; field <= last_field; field++) {
      if (field != err)
        this->set_block_[n++] = this->status_[field];
    }
    this->set_block_[n++] = 0x00;
    this->set_size_ = n;
  }
  for (size_t i = 0; i < count; i++) {
    const auto &change = changes[i];
    if (change.field == 0 || change.field == err || change.field > last_field)
      continue;
    this->set_block_[change.field < err ? change.field : change.field - 1] = change.value;
  }
  if (this->mdp_) {
    // TimerON without a program on the ESP runs auto mode Stop (pump at minimum): only the program sets it
    if (!this->program_)
      this->set_block_[MDP_FIELD_PROGRAM - 1] = 0;
  } else {
    // As stock: auto flow carries the feed minutes with auto mode Feed (Feed Time) and 0 with Stop
    const uint8_t auto_mode = this->set_block_[FIELD_AUTO_MODE - 1];
    if (auto_mode == AUTO_MODE_FEED) {
      this->set_block_[FIELD_AUTO_FLOW - 1] = this->set_block_[FIELD_FEED_TIME];
    } else if (auto_mode == AUTO_MODE_STOP) {
      this->set_block_[FIELD_AUTO_FLOW - 1] = 0;
    }
  }
  this->set_tries_ = 0;
  this->set_waiting_ = true;
  this->set_acked_ = false;
  this->send_set_();
}

void Jebao::send_set_() {
  this->send_frame_(this->set_block_.data(), this->set_size_);
  this->set_sent_ = millis();
  this->set_tries_++;
}

#ifdef USE_TIME
void Jebao::send_clock_() {
  ESPTime t = this->time_id_->now();
  if (!t.is_valid())
    return;
  if (this->mdp_) {
    // MDP: Wi-Fi 1 connected / 0 not, cloud 1 while an API client (HA) is connected, then 00
    uint8_t wifi = 0x00;
#ifdef USE_WIFI
    if (wifi::global_wifi_component != nullptr && wifi::global_wifi_component->is_connected())
      wifi = 0x01;
#endif
    uint8_t cloud = 0x00;
#ifdef USE_API
    if (api::global_api_server != nullptr && api::global_api_server->is_connected())
      cloud = 0x01;
#endif
    const uint8_t frame[] = {CMD_CLOCK, t.hour, t.minute, t.second, wifi, cloud, 0x00};
    this->send_frame_(frame, sizeof(frame));
    return;
  }
  // Wi-Fi state for the pump's display: 3 on the router, 2 not; then 00; then 01 while an app (HA) is connected
  uint8_t wifi_state = 0x02;
#ifdef USE_WIFI
  if (wifi::global_wifi_component != nullptr && wifi::global_wifi_component->is_connected())
    wifi_state = 0x03;
#endif
  uint8_t app_state = 0x00;
#ifdef USE_API
  if (api::global_api_server != nullptr && api::global_api_server->is_connected())
    app_state = 0x01;
#endif
  const uint8_t frame[] = {CMD_CLOCK, t.hour, t.minute, t.second, wifi_state, 0x00, app_state};
  this->send_frame_(frame, sizeof(frame));
}
#endif

void Jebao::send_frame_(const uint8_t *data, size_t len) {
  const uint8_t frame_len = len + 2;
  uint8_t sum = frame_len;
  for (size_t i = 0; i < len; i++)
    sum += data[i];
  const uint8_t head[] = {HEADER_1, HEADER_2, frame_len};
  this->write_array(head, sizeof(head));
  this->write_array(data, len);
  this->write_byte(sum);
#if ESPHOME_LOG_LEVEL >= ESPHOME_LOG_LEVEL_VERBOSE
  char hex[format_hex_pretty_size(40)];
  ESP_LOGV(TAG, "TX %s", format_hex_pretty_to(hex, data, len, ' '));
#endif
}

}  // namespace esphome::jebao
