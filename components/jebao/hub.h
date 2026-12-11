#pragma once

#include <string>
#include <utility>

#include "esphome/components/uart/uart.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"

namespace esphome::jebao {

/// What every Jebao hub (MOW, MDP: F5 0A link; MD-4: Gizwits serial protocol) offers the shared entities.
class JebaoHub : public Component, public uart::UARTDevice {
 public:
  /// Called with the model the main board reports.
  template<typename F> void add_on_model_callback(F &&func) { this->model_callbacks_.add(std::forward<F>(func)); }

 protected:
  CallbackManager<void(const std::string &)> model_callbacks_;
};

}  // namespace esphome::jebao
