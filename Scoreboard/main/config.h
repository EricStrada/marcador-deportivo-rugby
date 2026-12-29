/**
 * @file config.h  (marcador)
 * @brief Configuración de hardware y parámetros ajustables del marcador.
 *
 * Todo lo que dependa del montaje físico (pines, orden de los LED, límites de
 * corriente) está aquí para poder ajustarlo sin tocar la lógica.
 */
#pragma once

#include <stdint.h>

namespace cfg {

// ---------------------------------------------------------------------------
// Pines (apartado 2.2 de la especificación)
// ---------------------------------------------------------------------------
constexpr uint8_t kPinStripData = 18;    ///< Datos de la tira WS2812B (con 330 Ω en serie).
constexpr uint8_t kPinUp = 25;           ///< Pulsador Subir (a GND).
constexpr uint8_t kPinDown = 26;         ///< Pulsador Bajar (a GND).
constexpr uint8_t kPinPair = 32;         ///< Pulsador Emparejar (a GND).
constexpr uint8_t kPinRoleSwitch = 33;   ///< Selector de rol: abierto = local, a GND = visitante.
constexpr uint8_t kPinLedRed = 21;       ///< LED rojo de estado (activo a nivel alto).
constexpr uint8_t kPinLedGreen = 22;     ///< LED verde de estado (activo a nivel alto).

// ---------------------------------------------------------------------------
// Geometría de la tira (apartado 2.3)
// ---------------------------------------------------------------------------
constexpr uint8_t kLedsPerSegment = 3;
constexpr uint8_t kSegmentCount = 16;  ///< 7 (unidades) + 7 (decenas) + 2 (centenas).
constexpr uint16_t kNumLeds = kLedsPerSegment * kSegmentCount;  // 48

/**
 * Posición de cada segmento dentro de la cadena de la tira (0-15). El segmento
 * de posición k ocupa los LED [k*4, k*4+3]. Los índices de segmento son los
 * lógicos: a, b, c, d, e, f, g (bits 0-6 de la máscara de SevenSegment.h).
 *
 * El orden por defecto es el del apartado 2.3: unidades, decenas y centenas,
 * cada una con a..g, y la centena con segmentos "superior" e "inferior".
 * Si al montar la tira el orden real es distinto, se corrige AQUÍ.
 *
 * Orden físico de los segmentos en la cadena: 3 unidades, 2 decenas, 3 centenas
 * 3G -> 3A -> 3B -> 3C -> 3D -> 3E -> 3F
 * 2G -> 2A -> 2B -> 2C -> 2D -> 2E -> 2F
 * 1B -> 1C
 */
constexpr uint8_t kChainUnits[7] = {1, 2, 3, 4, 5, 6, 0};
constexpr uint8_t kChainTens[7] = {8, 9, 10, 11, 12, 13, 7};
constexpr uint8_t kChainHundreds[2] = {14, 15};  ///< Superior e inferior (siempre juntos).

// ---------------------------------------------------------------------------
// Alimentación y radio
// ---------------------------------------------------------------------------
/// Limita la corriente de la tira por software (red de seguridad, además del fusible).
constexpr bool kEnablePowerLimit = true;
constexpr uint32_t kPowerLimitMilliamps = 3300;  ///< Tope de la fuente de 5 V / 4 A con margen.

/// Modo Long Range de ESP-NOW. Debe coincidir con el controlador. A validar en campo.
constexpr bool kUseLongRange = false;

/// Salida de depuración por el puerto serie (115200 baudios).
constexpr bool kDebugSerial = true;

}  // namespace cfg
