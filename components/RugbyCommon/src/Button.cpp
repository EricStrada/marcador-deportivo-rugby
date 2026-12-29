
#include "Button.h"

#include "esp_timer.h"
#include "esp_err.h"

namespace rugby {

void Button::begin(uint8_t pin, uint32_t debounceMs) {
  pin_ = pin;
  debounceMs_ = debounceMs;

  // Configurar GPIO como entrada con resistencia pull-up interna.
  gpio_config_t io_conf = {};
  io_conf.pin_bit_mask = (1ULL << pin_);
  io_conf.mode = GPIO_MODE_INPUT;
  io_conf.pull_up_en = GPIO_PULLUP_ENABLE;
  io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
  io_conf.intr_type = GPIO_INTR_DISABLE;
  ESP_ERROR_CHECK(gpio_config(&io_conf));

  // Obtener el tiempo actual en milisegundos.
  const uint32_t now = static_cast<uint32_t>(esp_timer_get_time() / 1000);

  raw_ = stable_ = (gpio_get_level(static_cast<gpio_num_t>(pin_)) == 0);
  rawChange_ = pressStart_ = now;
  consumed_ = stable_;  // si arranca pulsado, no actuar al soltar
  pressedEvt_ = releasedEvt_ = false;
  crossedMask_ = 0;
  lastHold_ = 0;
}

void Button::update(uint32_t now) {
  pressedEvt_ = false;
  releasedEvt_ = false;

  // 1) Detectar cambios en la lectura cruda y reiniciar la ventana de estabilidad.
  const bool raw = (gpio_get_level(static_cast<gpio_num_t>(pin_)) == 0);
  if (raw != raw_) {
    raw_ = raw;
    rawChange_ = now;
  }

  // 2) Aceptar el nuevo estado solo si lleva estable el tiempo de antirrebote.
  if (raw_ != stable_ && (now - rawChange_) >= debounceMs_) {
    stable_ = raw_;
    if (stable_) {
      pressedEvt_ = true;
      pressStart_ = rawChange_;  // el inicio real de la pulsación, no el de la validación
      consumed_ = false;
      crossedMask_ = 0;
    } else {
      lastHold_ = rawChange_ - pressStart_;
      releasedEvt_ = !consumed_;
    }
  }
}

bool Button::crossed(uint32_t now, uint32_t thresholdMs, uint8_t slot) {
  if (!stable_ || slot > 3) return false;
  const uint8_t bit = static_cast<uint8_t>(1u << slot);
  if (crossedMask_ & bit) return false;
  if ((now - pressStart_) >= thresholdMs) {
    crossedMask_ |= bit;
    return true;
  }
  return false;
}

}  // namespace rugby
