
#include "LedDisplay.h"

#include <RugbyCommon.h>

#include "config.h"

#include <esp_err.h>
#include <driver/rmt.h>

using namespace rugby;

static_assert(cfg::kNumLeds == 48, "LedDisplay::leds_ está dimensionado para 48 LED");
static_assert(cfg::kSegmentCount * cfg::kLedsPerSegment == 48,
              "La configuración debe corresponder a 48 LED");

// Canal RMT utilizado para controlar la tira WS2812B.
static constexpr rmt_channel_t kRmtChannel = RMT_CHANNEL_0;

// WS2812B: 24 bits por LED y un último elemento para el reset.
static constexpr uint32_t kBitsPerLed = 24;
static constexpr uint32_t kLedCount = 48;
static constexpr uint32_t kResetDuration = 3200;  // 80 us a 40 MHz.
static constexpr uint32_t kRmtItemCount = kLedCount * kBitsPerLed + 1;

// Memoria estática: evita consumir varios KB de la pila de app_main.
static rmt_item32_t rmtItems[kRmtItemCount];

// Temporización WS2812B: reloj RMT de 10 MHz (clk_div = 8).
static constexpr uint16_t kT0H = 4;
static constexpr uint16_t kT0L = 9;
static constexpr uint16_t kT1H = 8;
static constexpr uint16_t kT1L = 5;

void LedDisplay::begin(uint8_t brightnessLevel, uint8_t colorIndex) {
  // Configurar el periférico RMT para transmitir los datos de la tira.
  rmt_config_t rmtConfig = {};
  rmtConfig.rmt_mode = RMT_MODE_TX;
  rmtConfig.channel = kRmtChannel;
  rmtConfig.gpio_num = static_cast<gpio_num_t>(cfg::kPinStripData);
  rmtConfig.clk_div = 8;
  rmtConfig.mem_block_num = 1;

  rmtConfig.tx_config.loop_en = false;
  rmtConfig.tx_config.carrier_en = false;
  rmtConfig.tx_config.idle_output_en = true;
  rmtConfig.tx_config.idle_level = RMT_IDLE_LEVEL_LOW;

  ESP_ERROR_CHECK(rmt_config(&rmtConfig));
  ESP_ERROR_CHECK(rmt_driver_install(kRmtChannel, 0, 0));

  brightness_ = brightnessValue(brightnessLevel);

  const Rgb c = colorRgb(colorIndex);
  color_ = {c.r, c.g, c.b};

  segBits_ = 0;
  paint();
}

void LedDisplay::setBrightnessLevel(uint8_t level) {
  brightness_ = brightnessValue(level);
  paint();
}

void LedDisplay::setColor(uint8_t colorIndex) {
  const Rgb c = colorRgb(colorIndex);
  color_ = {c.r, c.g, c.b};
  paint();
}

void LedDisplay::showScore(uint8_t value) {
  const bool hundreds = value >= 100;
  const bool tensOn = value >= 10;  // con centena (≥100) también se cumple

  setPattern(
      hundreds,
      tensOn ? digitMask((value / 10) % 10) : 0,
      digitMask(value % 10));
}

void LedDisplay::showBrightnessPage(uint8_t level) {
  // El nivel 10 se muestra como "10"; del 1 al 9 solo se enciende la cifra de unidades.
  setPattern(false, level >= 10 ? digitMask(level / 10) : 0, digitMask(level % 10));
}

void LedDisplay::showColorPage(uint8_t colorIndex) {
  // Decenas: la letra "C"; unidades: el índice de color.
  setPattern(false, glyphMask('C'), digitMask(colorIndex % 10));
}

void LedDisplay::showAll(bool on) {
  segBits_ = on ? 0xFFFF : 0;
  paint();
}

void LedDisplay::setPattern(bool hundreds, uint8_t tensMask, uint8_t unitsMask) {
  uint16_t bits = 0;

  for (uint8_t s = 0; s < 7; s++) {
    if (unitsMask & (1u << s)) {
      bits |= 1u << cfg::kChainUnits[s];
    }

    if (tensMask & (1u << s)) {
      bits |= 1u << cfg::kChainTens[s];
    }
  }

  if (hundreds) {
    bits |= 1u << cfg::kChainHundreds[0];
    bits |= 1u << cfg::kChainHundreds[1];
  }

  segBits_ = bits;
  paint();
}

void LedDisplay::paint() {
  // Aplicar brillo y preparar los píxeles.
  uint32_t channelSum = 0;

  for (uint8_t seg = 0; seg < cfg::kSegmentCount; seg++) {
    const bool enabled = (segBits_ & (1u << seg)) != 0;

    const uint8_t r = enabled
        ? static_cast<uint8_t>((static_cast<uint16_t>(color_.r) * brightness_) / 255)
        : 0;
    const uint8_t g = enabled
        ? static_cast<uint8_t>((static_cast<uint16_t>(color_.g) * brightness_) / 255)
        : 0;
    const uint8_t b = enabled
        ? static_cast<uint8_t>((static_cast<uint16_t>(color_.b) * brightness_) / 255)
        : 0;

    for (uint8_t i = 0; i < cfg::kLedsPerSegment; i++) {
      Pixel& pixel = leds_[seg * cfg::kLedsPerSegment + i];

      pixel.r = r;
      pixel.g = g;
      pixel.b = b;

      channelSum += r + g + b;
    }
  }

  // Aplicar el límite de consumo configurado, si está habilitado.
  // Estimación aproximada: 5 mA por LED más 20 mA por canal a plena escala.
  uint16_t powerScale = 255;

  if (cfg::kEnablePowerLimit) {
    const uint32_t idleCurrent = kLedCount * 5;
    const uint32_t ledCurrent = (channelSum * 20) / 255;
    const uint32_t estimatedCurrent = idleCurrent + ledCurrent;

    if (estimatedCurrent > cfg::kPowerLimitMilliamps &&
        estimatedCurrent > idleCurrent &&
        cfg::kPowerLimitMilliamps > idleCurrent) {
      powerScale = static_cast<uint16_t>(
          ((cfg::kPowerLimitMilliamps - idleCurrent) * 255) /
          (estimatedCurrent - idleCurrent));
    } else if (cfg::kPowerLimitMilliamps <= idleCurrent) {
      powerScale = 0;
    }
  }

  // Codificar cada LED en orden GRB, que es el formato de WS2812B.
  uint32_t itemIndex = 0;

  for (uint8_t i = 0; i < cfg::kNumLeds; i++) {
    const Pixel& pixel = leds_[i];

    const uint8_t channels[3] = {
        static_cast<uint8_t>((static_cast<uint16_t>(pixel.g) * powerScale) / 255),
        static_cast<uint8_t>((static_cast<uint16_t>(pixel.r) * powerScale) / 255),
        static_cast<uint8_t>((static_cast<uint16_t>(pixel.b) * powerScale) / 255)
    };

    for (uint8_t channel = 0; channel < 3; channel++) {
      const uint8_t value = channels[channel];

      for (int8_t bit = 7; bit >= 0; bit--) {
        const bool one = (value & (1u << bit)) != 0;

        rmt_item32_t& item = rmtItems[itemIndex++];

        item.level0 = 1;
        item.duration0 = one ? kT1H : kT0H;
        item.level1 = 0;
        item.duration1 = one ? kT1L : kT0L;
      }
    }
  }

  // Intervalo de nivel bajo para que la tira registre la nueva trama.
  rmt_item32_t& resetItem = rmtItems[itemIndex++];
  resetItem.level0 = 0;
  resetItem.duration0 = kResetDuration;
  resetItem.level1 = 0;
  resetItem.duration1 = 1;

  // Transmitir y esperar a que termine antes de modificar la trama.
  ESP_ERROR_CHECK(rmt_write_items(
      kRmtChannel,
      rmtItems,
      itemIndex,
      true));
}
