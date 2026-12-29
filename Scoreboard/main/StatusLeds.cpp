
#include "StatusLeds.h"

#include <RugbyCommon.h>

#include "config.h"

#include <driver/gpio.h>
#include <esp_err.h>

using namespace rugby;

void StatusLeds::begin() {
  gpio_config_t io_conf = {};
  io_conf.pin_bit_mask =
      (1ULL << cfg::kPinLedRed) |
      (1ULL << cfg::kPinLedGreen);
  io_conf.mode = GPIO_MODE_OUTPUT;
  io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
  io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
  io_conf.intr_type = GPIO_INTR_DISABLE;

  ESP_ERROR_CHECK(gpio_config(&io_conf));

  write(false, false);
}

void StatusLeds::write(bool red, bool green) {
  gpio_set_level(
      static_cast<gpio_num_t>(cfg::kPinLedRed),
      red ? 1 : 0);

  gpio_set_level(
      static_cast<gpio_num_t>(cfg::kPinLedGreen),
      green ? 1 : 0);
}

void StatusLeds::update(LinkState state, uint32_t now) {
  switch (state) {
    case LinkState::Local:
      write(false, false);
      break;

    case LinkState::Unpaired:
      write(((now / timing::kLedSlowBlinkMs) % 2) == 0, false);
      break;

    case LinkState::Pairing: {
      const bool phase = ((now / timing::kLedFastBlinkMs) % 2) == 0;
      write(phase, !phase);
      break;
    }

    case LinkState::PairedNoLink:
      write(true, false);
      break;

    case LinkState::Linked:
      write(false, true);
      break;
  }
}
