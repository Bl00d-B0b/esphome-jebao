#pragma once

#include "esphome/components/event/event.h"
#include "esphome/components/jebao/gizwits.h"

namespace esphome::jebao {

/// Gizwits: Wi-Fi requests from the MCU (Gizwits 0x09 config mode, 0x0B reset). Reported only.
class JebaoGizwitsRequestEvent final : public event::Event, public Parented<JebaoGizwits> {
 public:
  void register_listener() {
    this->parent_->add_on_request_callback([this](uint8_t request) {
      if (request == GIZWITS_REQUEST_CONFIG) {
        this->trigger("config");
      } else if (request == GIZWITS_REQUEST_RESET) {
        this->trigger("reset");
      }
    });
  }
};

}  // namespace esphome::jebao
