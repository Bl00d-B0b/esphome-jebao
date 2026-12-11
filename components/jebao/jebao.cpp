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
static constexpr uint8_t CMD_MODEL = 0x03;
static constexpr uint8_t CMD_CLOCK = 0x04;
static constexpr uint8_t CMD_REQUEST = 0x05;

// Status poll 01 00; the main board answers with a status frame
static constexpr uint32_t POLL_INTERVAL_MS = 1500;
#ifdef USE_UART_TX_BREAK
// mcu_watchdog action reset reboots when this many resets in a row brought no status
static constexpr uint8_t MAX_UNANSWERED_RESETS = 3;
#endif
// A frame cut short is dropped when nothing follows for this long (a byte takes 1 ms)
static constexpr uint32_t RX_GAP_MS = 200;
// Without a status for more than this many polls a set frame would carry old values: changes are dropped
static constexpr uint8_t STALE_POLLS = 3;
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
  const uint32_t rx_now = millis();
  if (this->rx_len_ != 0 && !this->available() && rx_now - this->last_rx_ > RX_GAP_MS)
    this->rx_len_ = 0;
  uint8_t byte;
  while (this->available() && this->read_byte(&byte)) {
    this->last_rx_ = rx_now;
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
#ifdef USE_UART_TX_BREAK
    // nothing is sent while TX is held low
    if (this->tx_break_active_) {
      this->last_poll_ = now;
      return;
    }
#endif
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
                "Jebao:\n"
                "  Model: %s\n"
                "  Status fields: %u\n"
                "  Error field: %u\n"
                "  Program field: %u",
                this->model_.empty() ? "unknown" : this->model_.c_str(), this->layout_.fields,
                this->layout_.error_field, this->layout_.program_field);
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
      // 01 and the fields; one unused byte may follow
      if (len == this->layout_.fields + 1U || len == this->layout_.fields + 2U) {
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
      if (len >= 3 && data[1] == 0x00 && data[2] == 0x01) {
        this->handle_model_(data + 3, len - 3);
        return;
      }
      // any other answer format is shown as received
      if (len > 1) {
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
  char hex[format_hex_pretty_size(MAX_FIELDS + 2)];
  // The byte after the fields is a filler the stock firmware never reads (always 00): another value means
  // another main board
  const size_t filler = this->layout_.fields + 1U;
  if (len > filler && status[filler] != 0) {
    if (!this->filler_warned_) {
      this->filler_warned_ = true;
      ESP_LOGW(TAG, "Status filler byte is not 00: %s", format_hex_pretty_to(hex, data, len, ' '));
    }
    status[filler] = 0;
  }
  // bits 6-7 dropped as stock
  if (this->layout_.error_field != 0)
    status[this->layout_.error_field] &= ERROR_MASK;
  if (this->has_status_ && status == this->status_)
    return;
  this->status_ = status;
  this->has_status_ = true;
  ESP_LOGD(TAG, "Status: %s", format_hex_pretty_to(hex, data, len, ' '));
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
  if (!this->has_status_ || this->polls_unanswered_ > STALE_POLLS) {
    ESP_LOGW(TAG, "No current status from the main board, change dropped");
    return;
  }
  // Earlier changes stay until a status shows them
  if (!this->set_waiting_ && !this->set_acked_)
    this->changed_ = 0;
  for (size_t i = 0; i < count; i++) {
    const uint8_t field = changes[i].field;
    if (field == 0 || field > this->layout_.fields)
      continue;
    this->pending_[field] = changes[i].value;
    this->changed_ |= 1UL << field;
  }
  this->set_tries_ = 0;
  this->set_waiting_ = true;
  this->set_acked_ = false;
  this->send_set_();
}

void Jebao::send_set_() {
  // The latest status with the changes, so a resend never carries an old value of another field
  StatusBlock image = this->status_;
  for (uint8_t field = 1; field <= this->layout_.fields; field++) {
    if ((this->changed_ & (1UL << field)) != 0)
      set_image_field(image, this->layout_, field, this->pending_[field]);
  }
  if (this->program_ != nullptr) {
    this->program_->apply_program(image);
  } else {
    clear_program_flag(image, this->layout_);
  }
  SetFrame frame;
  const size_t size = build_set_frame(image, this->layout_, frame);
  this->send_frame_(frame.data(), size);
  this->set_sent_ = millis();
  this->set_tries_++;
}

#ifdef USE_TIME
void Jebao::send_clock_() {
  ESPTime t = this->time_id_->now();
  if (!t.is_valid())
    return;
  uint8_t frame[] = {CMD_CLOCK, t.hour, t.minute, t.second, 0x00, 0x00, 0x00};
  if (this->clock_wifi_.byte != 0) {
    bool connected = false;
#ifdef USE_WIFI
    connected = wifi::global_wifi_component != nullptr && wifi::global_wifi_component->is_connected();
#endif
    frame[3 + this->clock_wifi_.byte] = connected ? this->clock_wifi_.on : this->clock_wifi_.off;
  }
  if (this->clock_api_.byte != 0) {
    bool connected = false;
#ifdef USE_API
    connected = api::global_api_server != nullptr && api::global_api_server->is_connected();
#endif
    frame[3 + this->clock_api_.byte] = connected ? this->clock_api_.on : this->clock_api_.off;
  }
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
