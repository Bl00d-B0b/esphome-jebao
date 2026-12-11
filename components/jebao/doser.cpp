#include "doser.h"

#include <algorithm>
#include <cstring>

#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#ifdef USE_API
#include "esphome/components/api/api_server.h"
#endif
#ifdef USE_WIFI
#include "esphome/components/wifi/wifi_component.h"
#endif

namespace esphome::jebao {

static const char *const TAG = "jebao.doser";

static constexpr uint8_t CMD_INFO = 0x01;
static constexpr uint8_t CMD_CONTROL = 0x03;
static constexpr uint8_t CMD_REPORT = 0x05;
static constexpr uint8_t CMD_HEARTBEAT = 0x07;
static constexpr uint8_t CMD_CONFIG = 0x09;
static constexpr uint8_t CMD_RESET = 0x0B;
static constexpr uint8_t CMD_WIFI = 0x0D;
static constexpr uint8_t CMD_ILLEGAL = 0x11;
static constexpr uint8_t CMD_TIME = 0x17;

static constexpr uint8_t ACTION_WRITE = 0x01;
static constexpr uint8_t ACTION_READ = 0x02;
static constexpr uint8_t ACTION_READ_REPLY = 0x03;
static constexpr uint8_t ACTION_REPORT = 0x04;

static constexpr uint8_t ILLEGAL_CHECKSUM = 0x01;
static constexpr uint8_t ILLEGAL_COMMAND = 0x02;
static constexpr uint8_t CMD_ILLEGAL_FROM = 0x90;

// As the stock module: a request is sent 3 times with the same sn
static constexpr uint8_t REQUEST_TRIES = 3;
static constexpr uint32_t INFO_RETRY_MS = 5000;
static constexpr uint32_t HEARTBEAT_MS = 55000;
static constexpr uint8_t HEARTBEAT_MAX_MISSED = 2;
static constexpr uint8_t MAX_UNANSWERED_RESETS = 3;
// As the stock module: the word goes out on a change and every 10 min, the RSSI level is read every 3 min
static constexpr uint32_t WIFI_REFRESH_MS = 600000;
static constexpr uint32_t RSSI_CHECK_MS = 180000;
// Frame log: payload bytes per line, changed status bytes listed per report
static constexpr size_t LOG_ROW = 32;
// versions 32, product key 32, binding timeout 2, attributes 8
static constexpr size_t INFO_LOG_BYTES = 74;
static constexpr uint8_t LOG_CHANGES = 24;

void JebaoDoser::setup() { this->tx_buf_.reserve(DOSER_FRAME_MAX); }

void JebaoDoser::loop() {
  this->read_uart_();
  const uint32_t now = millis();

#ifdef USE_UART_TX_BREAK
  // nothing is sent while TX is held low
  if (this->tx_break_active_) {
    if (now - this->tx_break_start_ < this->watchdog_reset_time_)
      return;
    this->parent_->set_tx_break(false);
    this->tx_break_active_ = false;
    this->last_info_ = 0;
  }
#endif

  if (this->has_pending_ &&
      now - this->pending_sent_ >= gizwits_reply_timeout_ms(this->pending_.payload.size() + GIZWITS_OVERHEAD)) {
    if (this->pending_tries_ < REQUEST_TRIES) {
      ESP_LOGD(TAG, "Retrying 0x%02X %s sn=%u", this->pending_.cmd, this->pending_name_(), this->pending_sn_);
      this->send_frame_(this->pending_.cmd, this->pending_sn_, this->pending_.payload.data(),
                        this->pending_.payload.size());
      this->pending_sent_ = now;
      this->pending_tries_++;
    } else {
      this->has_pending_ = false;
      this->request_failed_(this->pending_.cmd);
    }
  }

  if (!this->info_ok_) {
    if (this->queue_.empty() && !this->has_pending_ &&
        (this->last_info_ == 0 || now - this->last_info_ >= INFO_RETRY_MS)) {
      this->last_info_ = now;
      this->request_(CMD_INFO, {});
    }
  } else {
    if (now - this->last_heartbeat_ >= HEARTBEAT_MS) {
      this->last_heartbeat_ = now;
      this->request_(CMD_HEARTBEAT, {});
    }
    const uint16_t wifi = this->wifi_status_(now);
    if (wifi != this->sent_wifi_status_ || now - this->last_wifi_ >= WIFI_REFRESH_MS) {
      this->sent_wifi_status_ = wifi;
      this->last_wifi_ = now;
      this->request_(CMD_WIFI, {static_cast<uint8_t>(wifi >> 8), static_cast<uint8_t>(wifi)});
    }
    if (this->clock_pending_)
      this->write_clock_();
  }

  if (!this->has_pending_)
    this->send_next_();
}

void JebaoDoser::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Jebao (Gizwits):\n"
                "  Model: %s\n"
                "  Expected product key: %s\n"
                "  Status: %u bytes, %u writable, %u flag bytes\n"
                "  MCU link: %s",
                this->model_.empty() ? "unknown" : this->model_.c_str(), this->product_key_,
                static_cast<unsigned>(this->status_.size()), static_cast<unsigned>(this->write_base_.size()),
                this->flag_bytes_, YESNO(this->link_ok_));
  ESP_LOGCONFIG(TAG, "  Clock sync: %s", YESNO(this->has_clock_));
#ifdef USE_TIME
  ESP_LOGCONFIG(TAG, "  Network time: %s", YESNO(this->time_id_ != nullptr));
#endif
  if (this->watchdog_polls_ != 0) {
    const char *action = "reboot";
#ifdef USE_UART_TX_BREAK
    if (this->watchdog_reset_time_ != 0)
      action = "reset";
#endif
    ESP_LOGCONFIG(TAG, "  MCU watchdog: %s after %u missed polls", action, this->watchdog_polls_);
  }
}

void JebaoDoser::read_uart_() {
  uint8_t byte;
  while (this->available() && this->read_byte(&byte)) {
    switch (this->decoder_.feed(byte)) {
      case GizwitsDecoder::FRAME:
        this->handle_frame_(this->decoder_.cmd(), this->decoder_.sn(), this->decoder_.payload(),
                            this->decoder_.payload_size());
        break;
      case GizwitsDecoder::BAD_CHECKSUM: {
        const uint8_t sn = this->decoder_.sn();
        ESP_LOGW(TAG, "Bad checksum 0x%02X sn=%u", this->decoder_.cmd(), sn);
        // as the stock module: a broken ack is not reported
        if (this->decoder_.cmd() % 2 != 0) {
          const uint8_t illegal[] = {sn, ILLEGAL_CHECKSUM};
          this->send_frame_(CMD_ILLEGAL, sn, illegal, sizeof(illegal));
        }
        break;
      }
      case GizwitsDecoder::BAD_LENGTH:
        ESP_LOGV(TAG, "Bad frame length");
        break;
      default:
        break;
    }
  }
}

void JebaoDoser::handle_frame_(uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len) {
  this->log_frame_("RX", cmd, sn, payload, len);
  this->polls_unanswered_ = 0;
#ifdef USE_UART_TX_BREAK
  this->watchdog_resets_ = 0;
#endif
  if (this->info_ok_)
    this->link_ok_ = true;
  // Replies to our requests: cmd + 1, same sn
  if (this->has_pending_ && gizwits_is_reply(cmd, sn, this->pending_.cmd, this->pending_sn_)) {
    this->has_pending_ = false;
    switch (cmd - 1) {
      case CMD_INFO:
        this->handle_info_(payload, len);
        break;
      case CMD_HEARTBEAT:
        this->missed_heartbeats_ = 0;
        break;
      case CMD_CONTROL:
        if (len >= 1 && payload[0] == ACTION_READ_REPLY)
          this->handle_status_(payload, len);
        break;
      default:
        break;
    }
    return;
  }

  // Frames from the MCU: ack each, act on a repeated sn only once
  const bool repeat = this->has_mcu_frame_ && cmd == this->last_mcu_cmd_ && sn == this->last_mcu_sn_;
  switch (cmd) {
    case CMD_REPORT:
      this->send_frame_(CMD_REPORT + 1, sn, nullptr, 0);
      if (!repeat && len >= 1 && payload[0] == ACTION_REPORT)
        this->handle_status_(payload, len);
      break;
    case CMD_CONFIG:
      this->send_frame_(CMD_CONFIG + 1, sn, nullptr, 0);
      if (!repeat) {
        ESP_LOGI(TAG, "MCU requested Wi-Fi config mode %u; ignored", len >= 1 ? payload[0] : 0);
        this->request_callbacks_.call(DOSER_REQUEST_CONFIG, len >= 1 ? payload[0] : 0);
      }
      break;
    case CMD_RESET:
      this->send_frame_(CMD_RESET + 1, sn, nullptr, 0);
      if (!repeat) {
        ESP_LOGI(TAG, "MCU requested a Wi-Fi reset; ignored");
        this->request_callbacks_.call(DOSER_REQUEST_RESET, 0);
      }
      break;
    case CMD_TIME:
      this->handle_time_request_(sn);
      break;
    case CMD_ILLEGAL:
      this->send_frame_(CMD_ILLEGAL + 1, sn, nullptr, 0);
      if (!repeat)
        ESP_LOGW(TAG, "MCU reported an illegal message: sn=%u error=%u", len >= 1 ? payload[0] : 0,
                 len >= 2 ? payload[1] : 0);
      break;
    case CMD_ILLEGAL + 1:
      break;
    default: {
      if (cmd % 2 == 0) {
        ESP_LOGD(TAG, "Unexpected reply 0x%02X %s sn=%u", cmd, gizwits_command_name(cmd, payload, len), sn);
        break;
      }
      ESP_LOGW(TAG, "Unsupported MCU command 0x%02X %s sn=%u len=%u", cmd, gizwits_command_name(cmd, payload, len), sn,
               static_cast<unsigned>(len));
      // as the stock module: an empty ack below 0x90, an illegal message report from there
      if (cmd < CMD_ILLEGAL_FROM) {
        this->send_frame_(cmd + 1, sn, nullptr, 0);
      } else {
        const uint8_t illegal[] = {sn, ILLEGAL_COMMAND};
        this->send_frame_(CMD_ILLEGAL, sn, illegal, sizeof(illegal));
      }
      break;
    }
  }
  this->has_mcu_frame_ = true;
  this->last_mcu_cmd_ = cmd;
  this->last_mcu_sn_ = sn;
}

static std::string ascii_field(const uint8_t *data, size_t len) {
  std::string out;
  for (size_t i = 0; i < len; i++) {
    if (data[i] >= 0x20 && data[i] <= 0x7E)
      out += static_cast<char>(data[i]);
  }
  return out;
}

void JebaoDoser::handle_info_(const uint8_t *payload, size_t len) {
  // protocol 8, P0 8, hardware 8, software 8 (ASCII), product key 32, binding timeout 2, device attributes 8, ...
  if (len < 64) {
    ESP_LOGW(TAG, "Short device info len=%u", static_cast<unsigned>(len));
    return;
  }
  const std::string protocol = ascii_field(payload, 8);
  const std::string p0 = ascii_field(payload + 8, 8);
  const std::string hw = ascii_field(payload + 16, 8);
  const std::string sw = ascii_field(payload + 24, 8);
  const std::string key = ascii_field(payload + 32, 32);
  this->key_ok_ = key == this->product_key_;
  this->model_ = key + " (protocol " + protocol + ", P0 " + p0 + ", hw " + hw + ", sw " + sw + ")";
  if (this->key_ok_) {
    ESP_LOGI(TAG, "MCU link up: %s", this->model_.c_str());
  } else {
    ESP_LOGE(TAG, "MCU product key %s, expected %s; writes blocked", key.c_str(), this->product_key_);
  }
  this->info_ok_ = true;
  this->missed_heartbeats_ = 0;
  this->last_heartbeat_ = millis();
  this->sent_wifi_status_ = 0xFFFF;
  this->link_ok_ = true;
  this->model_callbacks_.call(this->model_);
  // full status once; after that the MCU reports every change
  this->request_(CMD_CONTROL, {ACTION_READ});
}

void JebaoDoser::handle_status_(const uint8_t *payload, size_t len) {
  if (len < 1 + this->status_.size()) {
    ESP_LOGW(TAG, "Short status len=%u expected=%u", static_cast<unsigned>(len),
             static_cast<unsigned>(1 + this->status_.size()));
    return;
  }
  const uint8_t *data = payload + 1;
  std::memcpy(this->write_base_.data(), data, this->write_base_.size());
  if (this->has_status_ && std::memcmp(this->status_.data(), data, this->status_.size()) == 0)
    return;
#if ESPHOME_LOG_LEVEL >= ESPHOME_LOG_LEVEL_VERBOSE
  if (this->has_status_) {
    uint8_t shown = 0;
    for (size_t i = 0; i < this->status_.size() && shown < LOG_CHANGES; i++) {
      if (this->status_[i] != data[i]) {
        ESP_LOGV(TAG, "Status byte %u: %02X -> %02X", static_cast<unsigned>(i), this->status_[i], data[i]);
        shown++;
      }
    }
  }
#endif
  std::memcpy(this->status_.data(), data, this->status_.size());
  this->has_status_ = true;
  this->status_callbacks_.call(this->status_);
}

void JebaoDoser::handle_time_request_(uint8_t sn) {
  // local year (2 B), month, day, hour, minute, second, UTC epoch (4 B). Stock answers 1970 while offline:
  // no reply without a valid time (the cloud bit, which makes the MCU ask, waits for it too).
  if (!this->time_valid_()) {
    ESP_LOGW(TAG, "No valid time; MCU time request not answered");
    return;
  }
#ifdef USE_TIME
  const ESPTime t = this->time_id_->now();
  const uint32_t epoch = t.timestamp;
  const uint8_t reply[] = {static_cast<uint8_t>(t.year >> 8),
                           static_cast<uint8_t>(t.year),
                           t.month,
                           t.day_of_month,
                           t.hour,
                           t.minute,
                           t.second,
                           static_cast<uint8_t>(epoch >> 24),
                           static_cast<uint8_t>(epoch >> 16),
                           static_cast<uint8_t>(epoch >> 8),
                           static_cast<uint8_t>(epoch)};
  ESP_LOGD(TAG, "Sending time to MCU: %04u-%02u-%02u %02u:%02u:%02u", t.year, t.month, t.day_of_month, t.hour, t.minute,
           t.second);
  this->send_frame_(CMD_TIME + 1, sn, reply, sizeof(reply));
#endif
}

bool JebaoDoser::time_valid_() const {
#ifdef USE_TIME
  return this->time_id_ != nullptr && this->time_id_->now().is_valid();
#else
  return false;
#endif
}

void JebaoDoser::sync_clock() {
  if (!this->has_clock_) {
    ESP_LOGW(TAG, "No mcu_clock configured; MCU clock not set");
    return;
  }
  this->clock_pending_ = true;
}

void JebaoDoser::write_clock_() {
#ifdef USE_TIME
  if (!this->has_status_ || !this->key_ok_ || !this->link_ok_ || !this->time_valid_())
    return;
  this->clock_pending_ = false;
  const ESPTime t = this->time_id_->now();
  // YMDData [year / 100, year % 100, month, day], HMSData [0, hour, minute, second]
  const uint8_t clock[] = {static_cast<uint8_t>(t.year / 100),
                           static_cast<uint8_t>(t.year % 100),
                           t.month,
                           t.day_of_month,
                           0,
                           t.hour,
                           t.minute,
                           t.second};
  auto payload = this->new_write_({this->clock_date_attr_, this->clock_time_attr_});
  std::memcpy(&payload[1 + this->flag_bytes_ + this->clock_date_byte_], clock, 4);
  std::memcpy(&payload[1 + this->flag_bytes_ + this->clock_time_byte_], &clock[4], 4);
  ESP_LOGI(TAG, "Setting MCU clock to %04u-%02u-%02u %02u:%02u:%02u", t.year, t.month, t.day_of_month, t.hour, t.minute,
           t.second);
  this->send_write_(std::move(payload));
#endif
}

uint32_t JebaoDoser::get_bits(uint8_t offset, uint8_t len) const {
  uint32_t block = 0;
  for (uint8_t i = 0; i < this->bit_bytes_; i++)
    block = (block << 8) | this->status_[i];
  return (block >> offset) & ((1u << len) - 1);
}

bool JebaoDoser::can_write_() {
  if (!this->info_ok_ || !this->has_status_) {
    ESP_LOGW(TAG, "No MCU status yet; write dropped");
  } else if (!this->key_ok_) {
    ESP_LOGE(TAG, "MCU product key mismatch (%s); write blocked", this->model_.c_str());
  } else {
    return true;
  }
  // put the entities back to the MCU's values
  if (this->has_status_)
    this->status_callbacks_.call(this->status_);
  return false;
}

std::vector<uint8_t> JebaoDoser::new_write_(std::initializer_list<uint8_t> attrs) const {
  // action, 40-bit big-endian flag mask (bit k = writable attribute k), writable area
  std::vector<uint8_t> payload(1 + this->flag_bytes_ + this->write_base_.size());
  payload[0] = ACTION_WRITE;
  for (uint8_t attr : attrs)
    gizwits_set_flag(&payload[1], this->flag_bytes_, attr);
  std::memcpy(&payload[1 + this->flag_bytes_], this->write_base_.data(), this->write_base_.size());
  return payload;
}

void JebaoDoser::send_write_(std::vector<uint8_t> payload) {
  std::memcpy(this->write_base_.data(), &payload[1 + this->flag_bytes_], this->write_base_.size());
  this->request_(CMD_CONTROL, std::move(payload));
}

void JebaoDoser::write_bits(uint8_t attr, uint8_t offset, uint8_t len, uint32_t value) {
  if (!this->can_write_())
    return;
  auto payload = this->new_write_({attr});
  uint8_t *vals = &payload[1 + this->flag_bytes_];
  const uint32_t mask = ((1u << len) - 1) << offset;
  uint32_t block = 0;
  for (uint8_t i = 0; i < this->bit_bytes_; i++)
    block = (block << 8) | vals[i];
  block = (block & ~mask) | ((value << offset) & mask);
  for (uint8_t i = this->bit_bytes_; i > 0; i--, block >>= 8)
    vals[i - 1] = block;
  this->send_write_(std::move(payload));
}

void JebaoDoser::write_value(uint8_t attr, uint16_t offset, uint8_t value) {
  this->write_bytes(attr, offset, &value, 1);
}

void JebaoDoser::write_bytes(uint8_t attr, uint16_t offset, const uint8_t *data, uint8_t len) {
  if (!this->can_write_() || offset + len > this->write_base_.size())
    return;
  auto payload = this->new_write_({attr});
  std::memcpy(&payload[1 + this->flag_bytes_ + offset], data, len);
  this->send_write_(std::move(payload));
}

std::vector<JebaoDoser::Dose> JebaoDoser::get_schedule(uint16_t offset) const {
  std::vector<Dose> doses;
  if (offset + DOSER_SCHEDULE_SIZE > this->status_.size())
    return doses;
  const uint8_t *slot = &this->status_[offset];
  for (uint8_t i = 0; i < DOSER_SCHEDULE_SLOTS; i++, slot += 4) {
    const uint16_t ml = (slot[2] << 8) | slot[3];
    if (ml != 0)
      doses.push_back({slot[0], slot[1], ml});
  }
  std::sort(doses.begin(), doses.end(),
            [](const Dose &a, const Dose &b) { return a.hour * 60 + a.minute < b.hour * 60 + b.minute; });
  return doses;
}

void JebaoDoser::request_(uint8_t cmd, std::vector<uint8_t> payload) {
  this->queue_.push_back({cmd, std::move(payload)});
}

void JebaoDoser::send_next_() {
  if (this->queue_.empty())
    return;
  this->pending_ = std::move(this->queue_.front());
  this->queue_.pop_front();
  this->pending_sn_ = ++this->sn_;
  this->pending_tries_ = 1;
  this->pending_sent_ = millis();
  this->has_pending_ = true;
  this->send_frame_(this->pending_.cmd, this->pending_sn_, this->pending_.payload.data(),
                    this->pending_.payload.size());
}

const char *JebaoDoser::pending_name_() const {
  return gizwits_command_name(this->pending_.cmd, this->pending_.payload.data(), this->pending_.payload.size());
}

void JebaoDoser::request_failed_(uint8_t cmd) {
  ESP_LOGW(TAG, "No reply to 0x%02X %s sn=%u after %u tries", cmd, this->pending_name_(), this->pending_sn_,
           REQUEST_TRIES);
  if ((cmd == CMD_HEARTBEAT || cmd == CMD_INFO) && this->polls_unanswered_ < 255) {
    this->polls_unanswered_++;
    if (this->check_watchdog_())
      return;
  }
  // no first status read, or missed heartbeats: handshake again (the status read follows it)
  if (cmd == CMD_CONTROL && !this->has_status_) {
    ESP_LOGW(TAG, "No MCU status; restarting handshake");
  } else if (cmd != CMD_HEARTBEAT) {
    return;
  } else if (++this->missed_heartbeats_ < HEARTBEAT_MAX_MISSED) {
    return;
  } else {
    ESP_LOGW(TAG, "Missed %u MCU heartbeats; restarting handshake", this->missed_heartbeats_);
  }
  this->link_ok_ = false;
  this->info_ok_ = false;
  this->last_info_ = 0;
  this->queue_.clear();
}

bool JebaoDoser::check_watchdog_() {
  // armed after the first status
  if (this->watchdog_polls_ == 0 || !this->has_status_ || this->polls_unanswered_ < this->watchdog_polls_)
    return false;
  ESP_LOGE(TAG, "MCU unresponsive for %u polls", this->polls_unanswered_);
#ifdef USE_UART_TX_BREAK
  if (this->watchdog_reset_time_ != 0) {
    if (this->watchdog_resets_ < MAX_UNANSWERED_RESETS && this->parent_->set_tx_break(true)) {
      this->watchdog_resets_++;
      this->tx_break_active_ = true;
      this->tx_break_start_ = millis();
      this->polls_unanswered_ = 0;
      this->missed_heartbeats_ = 0;
      this->link_ok_ = false;
      this->info_ok_ = false;
      this->queue_.clear();
      ESP_LOGW(TAG, "Resetting MCU link (%u of %u)", this->watchdog_resets_, MAX_UNANSWERED_RESETS);
      return true;
    }
    if (this->watchdog_resets_ == 0) {
      ESP_LOGE(TAG, "TX break unavailable; rebooting module");
    } else {
      ESP_LOGE(TAG, "MCU link resets failed; rebooting module");
    }
    App.safe_reboot();
    return true;
  }
#endif
  ESP_LOGE(TAG, "Rebooting module");
  App.safe_reboot();
  return true;
}

void JebaoDoser::send_frame_(uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len) {
  this->tx_buf_.clear();
  gizwits_encode(cmd, sn, payload, len, this->tx_buf_);
  this->write_array(this->tx_buf_);
  this->log_frame_("TX", cmd, sn, payload, len);
}

void JebaoDoser::log_frame_(const char *dir, uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len) {
  const char *name = gizwits_command_name(cmd, payload, len);
  if (len == 0) {
    ESP_LOGD(TAG, "%s 0x%02X %s sn=%u len=0", dir, cmd, name, sn);
    return;
  }
  char hex[format_hex_pretty_size(LOG_ROW)];
  ESP_LOGD(TAG, "%s 0x%02X %s sn=%u len=%u: %s", dir, cmd, name, sn, static_cast<unsigned>(len),
           format_hex_pretty_to(hex, payload, std::min(len, LOG_ROW), ' '));
#if ESPHOME_LOG_LEVEL >= ESPHOME_LOG_LEVEL_VERBOSE
  // the device info holds a secret after its attributes: never logged
  const size_t shown = cmd == CMD_INFO + 1 ? std::min(len, INFO_LOG_BYTES) : len;
  for (size_t i = LOG_ROW; i < shown; i += LOG_ROW)
    ESP_LOGV(TAG, "  %03u: %s", static_cast<unsigned>(i),
             format_hex_pretty_to(hex, &payload[i], std::min(shown - i, LOG_ROW), ' '));
#endif
}

uint16_t JebaoDoser::wifi_status_(uint32_t now) {
  bool router = false;
  bool client = false;
#ifdef USE_WIFI
  router = wifi::global_wifi_component != nullptr && wifi::global_wifi_component->is_connected();
  if (!router) {
    this->rssi_known_ = false;
  } else if (!this->rssi_known_ || now - this->last_rssi_ >= RSSI_CHECK_MS) {
    this->rssi_level_ = gizwits_rssi_level(wifi::global_wifi_component->wifi_rssi());
    this->last_rssi_ = now;
    this->rssi_known_ = true;
  }
#endif
#ifdef USE_API
  client = api::global_api_server != nullptr && api::global_api_server->is_connected();
#endif
  // the LCD shows Wi-Fi with the cloud bit; the MCU then asks for the time, so only with a valid one
  return gizwits_wifi_status(router, this->time_valid_(), client, this->rssi_level_);
}

}  // namespace esphome::jebao
