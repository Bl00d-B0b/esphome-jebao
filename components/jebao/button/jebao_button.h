#pragma once

#include "esphome/components/button/button.h"
#include "esphome/components/jebao/doser.h"

namespace esphome::jebao {

/// Gizwits: set the MCU clock to the local time (the app's Set Time).
class JebaoDoserSyncClockButton final : public button::Button, public Parented<JebaoDoser> {
 protected:
  void press_action() override { this->parent_->sync_clock(); }
};

}  // namespace esphome::jebao
