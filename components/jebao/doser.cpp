#include "doser.h"

#include <algorithm>
#include <cinttypes>
#include <cstring>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#ifdef USE_WIFI
#include "esphome/components/wifi/wifi_component.h"
#endif

namespace esphome::jebao {

static const char *const TAG = "jebao.doser";

// Gizwits serial protocol v4: FF FF | len (2 B, cmd..sum) | cmd | sn | flags 00 00 | payload | sum (len..payload)
static constexpr uint8_t HEADER = 0xFF;
// A 0xFF after the header is followed by a stuffed 0x55 (not counted in len or sum)
static constexpr uint8_t STUFF = 0x55;
static constexpr size_t FRAME_OVERHEAD = 9;  // FF FF len len cmd sn flags flags sum
static constexpr size_t RX_MAX = 1100;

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

// Spec: the reply comes within 200 ms, a request is resent up to 3 times with the same sn
static constexpr uint32_t REPLY_TIMEOUT_MS = 200;
static constexpr uint8_t REQUEST_TRIES = 4;
static constexpr uint32_t INFO_RETRY_MS = 5000;
static constexpr uint32_t HEARTBEAT_MS = 55000;
static constexpr uint8_t HEARTBEAT_MAX_MISSED = 2;
static constexpr uint32_t WIFI_REFRESH_MS = 600000;
static constexpr uint32_t CLOCK_CHECK_MS = 10000;

// 0x0D Wi-Fi status word
static constexpr uint16_t WIFI_STATION = 1 << 1;
static constexpr uint16_t WIFI_ROUTER = 1 << 4;
static constexpr uint16_t WIFI_CLOUD = 1 << 5;
static constexpr uint16_t WIFI_RSSI_SHIFT = 8;

void JebaoDoser::setup() { this->rx_buf_.reserve(RX_MAX); }

void JebaoDoser::loop() {
  this->read_uart_();
  const uint32_t now = millis();

  if (this->has_pending_ && now - this->pending_sent_ >= REPLY_TIMEOUT_MS) {
    if (this->pending_tries_ < REQUEST_TRIES) {
      ESP_LOGD(TAG, "Resend cmd 0x%02X sn %u", this->pending_.cmd, this->pending_sn_);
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
    const uint16_t wifi = this->wifi_status_();
    const uint16_t mask = ~(0x07 << WIFI_RSSI_SHIFT);
    if ((wifi & mask) != (this->sent_wifi_status_ & mask) || now - this->last_wifi_ >= WIFI_REFRESH_MS) {
      this->sent_wifi_status_ = wifi;
      this->last_wifi_ = now;
      this->request_(CMD_WIFI, {static_cast<uint8_t>(wifi >> 8), static_cast<uint8_t>(wifi)});
    }
    if (now - this->last_clock_check_ >= CLOCK_CHECK_MS) {
      this->last_clock_check_ = now;
      this->check_clock_();
    }
  }

  if (!this->has_pending_)
    this->send_next_();
}

void JebaoDoser::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Jebao doser (Gizwits):\n"
                "  Model: %s\n"
                "  Expected product key: %s\n"
                "  MCU link: %s",
                this->model_.empty() ? "unknown" : this->model_.c_str(), this->product_key_, YESNO(this->link_ok_));
#ifdef USE_TIME
  ESP_LOGCONFIG(TAG, "  Network time: %s", YESNO(this->time_id_ != nullptr));
#endif
}

void JebaoDoser::read_uart_() {
  uint8_t byte;
  while (this->available() && this->read_byte(&byte)) {
    const size_t len = this->rx_buf_.size();
    if (len < 2) {
      if (byte == HEADER) {
        this->rx_buf_.push_back(byte);
      } else {
        this->rx_buf_.clear();
      }
      continue;
    }
    // a length never starts with FF: one more FF is still the header
    if (len == 2 && byte == HEADER)
      continue;
    if (this->rx_escape_) {
      this->rx_escape_ = false;
      if (byte == STUFF)
        continue;
    }
    this->rx_buf_.push_back(byte);
    if (byte == HEADER)
      this->rx_escape_ = true;
    if (this->rx_buf_.size() == 4) {
      const uint16_t flen = (this->rx_buf_[2] << 8) | this->rx_buf_[3];
      if (flen < FRAME_OVERHEAD - 4 || flen + 4u > RX_MAX) {
        ESP_LOGV(TAG, "Bad length %u", flen);
        this->rx_buf_.clear();
        this->rx_escape_ = false;
        continue;
      }
      this->rx_need_ = flen + 4;
    }
    if (this->rx_buf_.size() < 4 || this->rx_buf_.size() < this->rx_need_)
      continue;

    const auto &f = this->rx_buf_;
    uint8_t sum = 0;
    for (size_t i = 2; i + 1 < f.size(); i++)
      sum += f[i];
    const uint8_t cmd = f[4];
    const uint8_t sn = f[5];
    if (sum != f.back()) {
      ESP_LOGW(TAG, "Bad checksum on cmd 0x%02X: 0x%02X, expected 0x%02X", cmd, sum, f.back());
      const uint8_t illegal[] = {sn, ILLEGAL_CHECKSUM};
      this->send_frame_(CMD_ILLEGAL, sn, illegal, sizeof(illegal));
    } else {
      this->handle_frame_(cmd, sn, &f[8], f.size() - FRAME_OVERHEAD);
    }
    this->rx_buf_.clear();
    this->rx_escape_ = false;
  }
}

void JebaoDoser::handle_frame_(uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len) {
  ESP_LOGV(TAG, "RX cmd 0x%02X sn %u, %u bytes", cmd, sn, static_cast<unsigned>(len));
  if (this->info_ok_)
    this->link_ok_ = true;
  // Replies to our requests: cmd + 1, same sn
  if (this->has_pending_ && cmd == this->pending_.cmd + 1 && sn == this->pending_sn_) {
    this->has_pending_ = false;
    switch (cmd - 1) {
      case CMD_INFO:
        this->handle_info_(payload, len);
        break;
      case CMD_HEARTBEAT:
        this->missed_heartbeats_ = 0;
        break;
      case CMD_CONTROL:
        if (len >= 1 + DOSER_P0_SIZE && payload[0] == ACTION_READ_REPLY)
          this->handle_status_(payload + 1);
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
      if (!repeat && len >= 1 + DOSER_P0_SIZE && payload[0] == ACTION_REPORT)
        this->handle_status_(payload + 1);
      break;
    case CMD_CONFIG:
      this->send_frame_(CMD_CONFIG + 1, sn, nullptr, 0);
      if (!repeat) {
        ESP_LOGI(TAG, "MCU asks for Wi-Fi config mode %u (ignored)", len >= 1 ? payload[0] : 0);
        this->request_callbacks_.call(DOSER_REQUEST_CONFIG, len >= 1 ? payload[0] : 0);
      }
      break;
    case CMD_RESET:
      this->send_frame_(CMD_RESET + 1, sn, nullptr, 0);
      if (!repeat) {
        ESP_LOGI(TAG, "MCU asks for a Wi-Fi reset (ignored)");
        this->request_callbacks_.call(DOSER_REQUEST_RESET, 0);
      }
      break;
    case CMD_TIME:
      this->handle_time_request_(sn);
      break;
    case CMD_ILLEGAL:
      this->send_frame_(CMD_ILLEGAL + 1, sn, nullptr, 0);
      if (!repeat)
        ESP_LOGW(TAG, "MCU reports an illegal message: sn %u, error %u", len >= 1 ? payload[0] : 0,
                 len >= 2 ? payload[1] : 0);
      break;
    case CMD_ILLEGAL + 1:
      break;
    default: {
      if (cmd % 2 == 0) {
        ESP_LOGD(TAG, "Unexpected reply 0x%02X sn %u", cmd, sn);
        break;
      }
      ESP_LOGW(TAG, "Unknown command 0x%02X from the MCU", cmd);
      const uint8_t illegal[] = {sn, ILLEGAL_COMMAND};
      this->send_frame_(CMD_ILLEGAL, sn, illegal, sizeof(illegal));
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
    ESP_LOGW(TAG, "Short device info (%u bytes)", static_cast<unsigned>(len));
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
    ESP_LOGI(TAG, "MCU: %s", this->model_.c_str());
  } else {
    ESP_LOGE(TAG, "MCU product key %s, expected %s: all writes are blocked", key.c_str(), this->product_key_);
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

void JebaoDoser::handle_status_(const uint8_t *data) {
  std::memcpy(this->write_base_.data(), data, DOSER_WRITABLE_SIZE);
  if (this->has_status_ && std::memcmp(this->status_.data(), data, DOSER_P0_SIZE) == 0)
    return;
  std::memcpy(this->status_.data(), data, DOSER_P0_SIZE);
  this->has_status_ = true;
  ESP_LOGD(TAG, "Status: bits 0x%06" PRIX32 ", channels %u, calib %u, time1 %u, open circuit %u", this->get_bits(0, 24),
           this->status_[3], this->status_[DOSER_BYTE_CALIB], this->status_[DOSER_BYTE_TIME1],
           this->status_[DOSER_BYTE_OPEN_CIRCUIT] & 1);
  this->status_callbacks_.call(this->status_);
}

void JebaoDoser::handle_time_request_(uint8_t sn) {
  // local year (2 B), month, day, hour, minute, second, UTC epoch (4 B). Stock answers 1970 while offline:
  // no reply without a valid time (the cloud bit, which makes the MCU ask, waits for it too).
  if (!this->time_valid_()) {
    ESP_LOGW(TAG, "MCU asks for the time, none valid yet: not answered");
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
  ESP_LOGD(TAG, "Time to the MCU: %04u-%02u-%02u %02u:%02u:%02u", t.year, t.month, t.day_of_month, t.hour, t.minute,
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
  if (!this->time_valid_()) {
    ESP_LOGW(TAG, "No valid time, clock not set");
    return;
  }
  if (!this->can_write_())
    return;
#ifdef USE_TIME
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
  auto payload = this->new_write_({DOSER_ATTR_YMD, DOSER_ATTR_HMS});
  std::memcpy(&payload[1 + DOSER_FLAG_BYTES + DOSER_BYTE_YMD], clock, sizeof(clock));
  ESP_LOGI(TAG, "Set the MCU clock to %04u-%02u-%02u %02u:%02u:%02u", t.year, t.month, t.day_of_month, t.hour, t.minute,
           t.second);
  this->send_write_(std::move(payload));
#endif
}

void JebaoDoser::check_clock_() {
#ifdef USE_TIME
  if (!this->has_status_ || !this->key_ok_ || !this->link_ok_ || !this->time_valid_())
    return;
  const ESPTime local = this->time_id_->now();
  const ESPTime utc = this->time_id_->utcnow();
  int32_t days = local.day_of_year - utc.day_of_year;
  if (days > 1) {
    days = -1;  // new year in UTC first
  } else if (days < -1) {
    days = 1;
  }
  const int32_t offset = days * 1440 + (local.hour * 60 + local.minute) - (utc.hour * 60 + utc.minute);
  const char *reason = nullptr;
  if (!this->clock_synced_) {
    reason = "boot";
  } else if (offset != this->clock_offset_) {
    reason = "UTC offset change";
  } else if (local.hour == 3 && local.day_of_year != this->clock_daily_day_) {
    reason = "daily";
  }
  if (local.hour == 3)
    this->clock_daily_day_ = local.day_of_year;
  if (reason == nullptr)
    return;
  ESP_LOGD(TAG, "Clock sync: %s", reason);
  this->clock_synced_ = true;
  this->clock_offset_ = offset;
  this->sync_clock();
#endif
}

uint32_t JebaoDoser::get_bits(uint8_t offset, uint8_t len) const {
  const uint32_t block = (this->status_[0] << 16) | (this->status_[1] << 8) | this->status_[2];
  return (block >> offset) & ((1u << len) - 1);
}

bool JebaoDoser::can_write_() {
  if (!this->info_ok_ || !this->has_status_) {
    ESP_LOGW(TAG, "No status from the MCU yet, write dropped");
  } else if (!this->key_ok_) {
    ESP_LOGE(TAG, "MCU is not the expected product (%s), write blocked", this->model_.c_str());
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
  std::vector<uint8_t> payload(1 + DOSER_FLAG_BYTES + DOSER_WRITABLE_SIZE);
  payload[0] = ACTION_WRITE;
  for (uint8_t attr : attrs)
    payload[DOSER_FLAG_BYTES - attr / 8] |= 1 << (attr % 8);
  std::memcpy(&payload[1 + DOSER_FLAG_BYTES], this->write_base_.data(), DOSER_WRITABLE_SIZE);
  return payload;
}

void JebaoDoser::send_write_(std::vector<uint8_t> payload) {
  std::memcpy(this->write_base_.data(), &payload[1 + DOSER_FLAG_BYTES], DOSER_WRITABLE_SIZE);
  this->request_(CMD_CONTROL, std::move(payload));
}

void JebaoDoser::write_bits(uint8_t attr, uint8_t offset, uint8_t len, uint32_t value) {
  if (!this->can_write_())
    return;
  auto payload = this->new_write_({attr});
  uint8_t *vals = &payload[1 + DOSER_FLAG_BYTES];
  const uint32_t mask = ((1u << len) - 1) << offset;
  uint32_t block = (vals[0] << 16) | (vals[1] << 8) | vals[2];
  block = (block & ~mask) | ((value << offset) & mask);
  vals[0] = block >> 16;
  vals[1] = block >> 8;
  vals[2] = block;
  this->send_write_(std::move(payload));
}

void JebaoDoser::write_value(uint8_t attr, uint16_t offset, uint8_t value) {
  if (!this->can_write_() || offset >= DOSER_WRITABLE_SIZE)
    return;
  auto payload = this->new_write_({attr});
  payload[1 + DOSER_FLAG_BYTES + offset] = value;
  this->send_write_(std::move(payload));
}

std::vector<JebaoDoser::Dose> JebaoDoser::get_schedule(uint8_t channel) const {
  std::vector<Dose> doses;
  if (channel < 1 || channel > 8)
    return doses;
  const uint8_t *slot = &this->status_[DOSER_BYTE_SCHEDULE_1 + DOSER_SCHEDULE_SIZE * (channel - 1)];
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

void JebaoDoser::request_failed_(uint8_t cmd) {
  ESP_LOGW(TAG, "No reply to cmd 0x%02X after %u tries", cmd, REQUEST_TRIES);
  // no first status read, or missed heartbeats: handshake again (the status read follows it)
  if (cmd == CMD_CONTROL && !this->has_status_) {
    ESP_LOGW(TAG, "No status from the MCU, handshake again");
  } else if (cmd != CMD_HEARTBEAT) {
    return;
  } else if (++this->missed_heartbeats_ < HEARTBEAT_MAX_MISSED) {
    return;
  } else {
    ESP_LOGW(TAG, "MCU missed %u heartbeats, handshake again", this->missed_heartbeats_);
  }
  this->link_ok_ = false;
  this->info_ok_ = false;
  this->last_info_ = 0;
  this->queue_.clear();
}

void JebaoDoser::send_frame_(uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len) {
  const uint16_t flen = len + FRAME_OVERHEAD - 4;
  const uint8_t head[] = {static_cast<uint8_t>(flen >> 8), static_cast<uint8_t>(flen), cmd, sn, 0x00, 0x00};
  uint8_t sum = 0;
  const uint8_t header[] = {HEADER, HEADER};
  this->write_array(header, sizeof(header));
  auto put = [this, &sum](uint8_t byte) {
    sum += byte;
    this->write_byte(byte);
    if (byte == HEADER)
      this->write_byte(STUFF);
  };
  for (uint8_t byte : head)
    put(byte);
  for (size_t i = 0; i < len; i++)
    put(payload[i]);
  const uint8_t checksum = sum;
  this->write_byte(checksum);
  if (checksum == HEADER)
    this->write_byte(STUFF);
  ESP_LOGV(TAG, "TX cmd 0x%02X sn %u, %u bytes", cmd, sn, static_cast<unsigned>(len));
}

uint16_t JebaoDoser::wifi_status_() const {
  uint16_t status = 0;
#ifdef USE_WIFI
  if (wifi::global_wifi_component != nullptr && wifi::global_wifi_component->is_connected()) {
    status |= WIFI_STATION | WIFI_ROUTER;
    const int rssi = wifi::global_wifi_component->wifi_rssi();
    const int level = clamp((rssi + 100) / 7, 0, 7);
    status |= level << WIFI_RSSI_SHIFT;
    // the LCD shows Wi-Fi with the cloud bit; the MCU then asks for the time, so only with a valid one
    if (this->time_valid_())
      status |= WIFI_CLOUD;
  }
#endif
  return status;
}

}  // namespace esphome::jebao
