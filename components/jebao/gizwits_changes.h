#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace esphome::jebao {

/// Changes of the writable area the status does not show yet. No ESPHome dependencies.
/// A write carries the whole writable area: the latest status with these changes, so neither an older status nor a
/// second change undoes the first one.
class GizwitsChanges {
 public:
  /// A change not sent by then is dropped, and so is one no status shows this long after its ack
  static constexpr uint32_t CHANGE_MS = 10000;
  /// A switch-off is tried again for this long, also over a lost link
  static constexpr uint32_t KEEP_OFF_MS = 300000;

  /// ON: not sent again once a status showed it, the run may be over. OFF: sent first and tried again until a status
  /// shows it.
  enum Kind : uint8_t { VALUE, ON, OFF };

  /// The bits of mask in the len (1-4) bytes at offset, read big-endian.
  void add(uint8_t attr, uint16_t offset, uint8_t len, uint32_t mask, uint32_t value, Kind kind, uint32_t now) {
    this->drop_([&](const Change &old) {
      return old.attr == attr && old.offset == offset && old.len == len && old.mask == mask;
    });
    this->changes_.push_back({now, now, mask, value & mask, offset, attr, len, kind, NEW});
  }

  /// Patch every change into a writable area.
  void apply(uint8_t *area) const {
    for (const auto &change : this->changes_) {
      uint32_t word = (read_(area, change) & ~change.mask) | change.value;
      for (uint8_t i = change.len; i > 0; i--, word >>= 8)
        area[change.offset + i - 1] = word;
    }
  }

  /// The attribute to write next, or -1. Its changes count as sent from here on.
  int next() {
    const Change *found = nullptr;
    for (const auto &change : this->changes_) {
      if (change.state == NEW && (found == nullptr || (change.kind == OFF && found->kind != OFF)))
        found = &change;
    }
    if (found == nullptr)
      return -1;
    const uint8_t attr = found->attr;
    this->set_state_(attr, NEW, SENT);
    return attr;
  }

  /// The attribute changed again after its write went out.
  bool superseded(uint8_t attr) const { return this->has_(attr, NEW); }
  /// The write still has something to change.
  bool open(uint8_t attr) const { return this->has_(attr, SENT); }
  /// The write was given up for a newer one: its changes go out again with it.
  void resend(uint8_t attr) { this->set_state_(attr, SENT, NEW); }

  void acked(uint8_t attr, uint32_t now) {
    for (auto &change : this->changes_) {
      if (change.attr == attr && change.state == SENT) {
        change.state = ACKED;
        change.acked = now;
      }
    }
  }

  /// No ack: a switch-off is tried again after the others that wait, other changes are dropped. True when one was.
  bool failed(uint8_t attr) {
    auto sent_off = [attr](const Change &change) {
      return change.attr == attr && change.state == SENT && change.kind == OFF;
    };
    std::stable_partition(this->changes_.begin(), this->changes_.end(),
                          [&](const Change &change) { return !sent_off(change); });
    for (auto &change : this->changes_) {
      if (sent_off(change))
        change.state = NEW;
    }
    return this->drop_([attr](const Change &change) { return change.attr == attr && change.state == SENT; });
  }

  /// The link went down: the switch-offs go out again after it, a start is never sent late. True when a change was
  /// dropped.
  bool link_lost() {
    for (auto &change : this->changes_) {
      if (change.kind == OFF)
        change.state = NEW;
    }
    return this->drop_([](const Change &change) { return change.kind != OFF; });
  }

  /// A switch-off waits for the main board.
  bool holds_off() const {
    return std::any_of(this->changes_.begin(), this->changes_.end(),
                       [](const Change &change) { return change.kind == OFF; });
  }

  /// A status arrived: the acked changes it shows are done, and so is every switch-on.
  void confirm(const uint8_t *area) {
    this->drop_(
        [area](const Change &change) { return (change.state == ACKED || change.kind == ON) && shown_(area, change); });
  }

  /// True when a change waited too long and the status has to be read again. Without a new status since its ack a
  /// switch-off stays; with one that does not show it, it is sent again. Other changes are dropped.
  bool expire(const uint8_t *area, bool current, uint32_t now) {
    bool expired = false;
    auto unconfirmed = [=](const Change &change) {
      return change.state == ACKED && current && now - change.acked >= CHANGE_MS;
    };
    for (auto &change : this->changes_) {
      if (change.kind == OFF && unconfirmed(change)) {
        expired = true;
        if (!shown_(area, change))
          change.state = NEW;
      }
    }
    expired |= this->drop_([&](const Change &change) {
      return (change.kind != OFF && unconfirmed(change)) ||
             (change.state == NEW && now - change.created >= (change.kind == OFF ? KEEP_OFF_MS : CHANGE_MS));
    });
    return expired;
  }

 protected:
  enum State : uint8_t { NEW, SENT, ACKED };
  struct Change {
    uint32_t created;
    uint32_t acked;
    uint32_t mask;
    uint32_t value;
    uint16_t offset;
    uint8_t attr;
    uint8_t len;
    Kind kind;
    State state;
  };

  static uint32_t read_(const uint8_t *area, const Change &change) {
    uint32_t word = 0;
    for (uint8_t i = 0; i < change.len; i++)
      word = (word << 8) | area[change.offset + i];
    return word;
  }
  static bool shown_(const uint8_t *area, const Change &change) {
    return (read_(area, change) & change.mask) == change.value;
  }

  bool has_(uint8_t attr, State state) const {
    return std::any_of(this->changes_.begin(), this->changes_.end(),
                       [=](const Change &change) { return change.attr == attr && change.state == state; });
  }
  void set_state_(uint8_t attr, State from, State to) {
    for (auto &change : this->changes_) {
      if (change.attr == attr && change.state == from)
        change.state = to;
    }
  }
  template<typename F> bool drop_(F &&match) {
    auto end = std::remove_if(this->changes_.begin(), this->changes_.end(), std::forward<F>(match));
    const bool dropped = end != this->changes_.end();
    this->changes_.erase(end, this->changes_.end());
    return dropped;
  }

  std::vector<Change> changes_;
};

}  // namespace esphome::jebao
