/**
 * @file Palette.h
 * @brief Paletas de brillo y color compartidas (apartado "Visualización").
 *
 * El marcador y el controlador usan las mismas tablas: el controlador solo
 * manda el *nivel* de brillo (1-10) y el *índice* de color (1-8), y cada
 * marcador los traduce a valores reales con estas funciones.
 */
#pragma once

#include <stdint.h>

namespace rugby {

constexpr uint8_t kBrightnessLevelMin = 1;
constexpr uint8_t kBrightnessLevelMax = 10;
constexpr uint8_t kColorMin = 1;
constexpr uint8_t kColorMax = 8;

/// Valores de fábrica (memoria vacía): brillo 5 y color 8 (azul).
constexpr uint8_t kDefaultBrightnessLevel = 5;
constexpr uint8_t kDefaultColor = 8;

/// Color RGB de 8 bits por canal.
struct Rgb {
  uint8_t r;
  uint8_t g;
  uint8_t b;
};

/// Limita un nivel de brillo al rango 1-10.
inline uint8_t clampBrightnessLevel(int level) {
  if (level < kBrightnessLevelMin) return kBrightnessLevelMin;
  if (level > kBrightnessLevelMax) return kBrightnessLevelMax;
  return static_cast<uint8_t>(level);
}

/// Limita un índice de color al rango 1-8.
inline uint8_t clampColor(int color) {
  if (color < kColorMin) return kColorMin;
  if (color > kColorMax) return kColorMax;
  return static_cast<uint8_t>(color);
}

/**
 * Traduce el nivel de brillo 1-10 al valor global de brillo (0-255).
 *
 * El nivel 10 es 200 y no 255 para limitar la corriente de la tira (apartado
 * 2.2). Si el transformador lo permite se puede subir hasta 210; si hace
 * falta más margen, bajar a 180.
 */
inline uint8_t brightnessValue(uint8_t level) {
  static const uint8_t kTable[10] = {8, 16, 28, 44, 64, 88, 112, 140, 170, 200};
  return kTable[clampBrightnessLevel(level) - 1];
}

/// Traduce el índice de color 1-8 a RGB: rojo, naranja, amarillo, verde, cian, magenta, blanco, azul.
inline Rgb colorRgb(uint8_t color) {
  static const Rgb kTable[8] = {
      {255, 0, 0},    // 1 Rojo
      {255, 80, 0},   // 2 Naranja
      {255, 180, 0},  // 3 Amarillo
      {0, 255, 0},    // 4 Verde
      {0, 255, 255},  // 5 Cian
      {255, 0, 255},  // 6 Magenta
      {255, 255, 255},  // 7 Blanco
      {0, 0, 255},    // 8 Azul
  };
  return kTable[clampColor(color) - 1];
}

}  // namespace rugby
