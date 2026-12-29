/**
 * @file SevenSegment.h
 * @brief Tabla de caracteres de 7 segmentos con asignación de bits *lógica*.
 *
 * Los bits son siempre los mismos, independientemente del cableado:
 *
 *   bit 0 = a (superior)         bit 4 = e (inferior izquierda)
 *   bit 1 = b (superior dcha.)   bit 5 = f (superior izquierda)
 *   bit 2 = c (inferior dcha.)   bit 6 = g (central)
 *   bit 3 = d (inferior)         bit 7 = punto decimal
 *
 * El marcador convierte estas máscaras en LED; el controlador las convierte en
 * bits de los 74HC595 con su propia tabla de cableado (SegmentDisplay).
 */
#pragma once

#include <stdint.h>

namespace rugby {

constexpr uint8_t SEG_A = 0x01;
constexpr uint8_t SEG_B = 0x02;
constexpr uint8_t SEG_C = 0x04;
constexpr uint8_t SEG_D = 0x08;
constexpr uint8_t SEG_E = 0x10;
constexpr uint8_t SEG_F = 0x20;
constexpr uint8_t SEG_G = 0x40;
constexpr uint8_t SEG_DP = 0x80;

/// Máscara de una cifra 0-9 (cualquier otro valor devuelve apagado).
inline uint8_t digitMask(uint8_t digit) {
  static const uint8_t kTable[10] = {
      SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F,          // 0
      SEG_B | SEG_C,                                          // 1
      SEG_A | SEG_B | SEG_D | SEG_E | SEG_G,                  // 2
      SEG_A | SEG_B | SEG_C | SEG_D | SEG_G,                  // 3
      SEG_B | SEG_C | SEG_F | SEG_G,                          // 4
      SEG_A | SEG_C | SEG_D | SEG_F | SEG_G,                  // 5
      SEG_A | SEG_C | SEG_D | SEG_E | SEG_F | SEG_G,          // 6
      SEG_A | SEG_B | SEG_C,                                  // 7
      SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F | SEG_G,  // 8
      SEG_A | SEG_B | SEG_C | SEG_D | SEG_F | SEG_G,          // 9
  };
  return digit < 10 ? kTable[digit] : 0;
}

/**
 * Máscara de un carácter. Cubre: 0-9, A, b, C, d, E, i, L, n, o, P, r, S, t,
 * u, guion, punto y espacio (apagado).
 *
 * Añadidos respecto a la lista de la especificación, necesarios para los
 * textos "OK" y "dnE" del controlador: 'O' (igual que el 0) y 'K', que no se
 * puede dibujar en 7 segmentos y se aproxima con una 'H'.
 * Cualquier carácter desconocido se muestra apagado.
 */
inline uint8_t glyphMask(char c) {
  if (c >= '0' && c <= '9') return digitMask(static_cast<uint8_t>(c - '0'));
  switch (c) {
    case 'A': return SEG_A | SEG_B | SEG_C | SEG_E | SEG_F | SEG_G;
    case 'b': return SEG_C | SEG_D | SEG_E | SEG_F | SEG_G;
    case 'C': return SEG_A | SEG_D | SEG_E | SEG_F;
    case 'd': return SEG_B | SEG_C | SEG_D | SEG_E | SEG_G;
    case 'E': return SEG_A | SEG_D | SEG_E | SEG_F | SEG_G;
    case 'i': return SEG_C;
    case 'L': return SEG_D | SEG_E | SEG_F;
    case 'n': return SEG_C | SEG_E | SEG_G;
    case 'o': return SEG_C | SEG_D | SEG_E | SEG_G;
    case 'O': return SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F;
    case 'P': return SEG_A | SEG_B | SEG_E | SEG_F | SEG_G;
    case 'r': return SEG_E | SEG_G;
    case 'S': return SEG_A | SEG_C | SEG_D | SEG_F | SEG_G;
    case 't': return SEG_D | SEG_E | SEG_F | SEG_G;
    case 'u': return SEG_C | SEG_D | SEG_E;
    case 'K': return SEG_B | SEG_C | SEG_E | SEG_F | SEG_G;  // aproximada con 'H'
    case '-': return SEG_G;
    case '.': return SEG_DP;
    default: return 0;  // ' ' y desconocidos
  }
}

}  // namespace rugby
