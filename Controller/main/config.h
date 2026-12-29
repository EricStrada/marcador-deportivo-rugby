
/**
 * @file config.h  (controlador)
 * @brief Configuración de hardware y parámetros ajustables del controlador.
 */
 #pragma once

 #include <stdint.h>
 
 namespace cfg {
 
 // ---------------------------------------------------------------------------
 // Pines (apartado 3.2 de la especificación)
 // ---------------------------------------------------------------------------
 
 /// Pulsadores de valor [display][botón]: display 0 = local, 1 = visitante.
 constexpr uint8_t kPinValue[2][4] = {
     {13, 14, 25, 26},  // local:     +1, +2, +3, +5
     {27, 32, 33, 4},   // visitante: +1, +2, +3, +5
 };
 
 /// Valor que aporta cada uno de los cuatro pulsadores de un lado.
 constexpr uint8_t kValueStep[4] = {1, 2, 3, 5};
 
 constexpr uint8_t kPinAddSub = 16;  ///< Selector sumar/restar: abierto = sumar, a GND = restar.
 constexpr uint8_t kPinMenu = 17;    ///< Pulsador Menú.
 
 // Bus SPI hacia los 74HC595 (solo salida)
 constexpr uint8_t kPinSck = 18;    ///< SRCLK.
 constexpr uint8_t kPinMosi = 23;   ///< SER (datos).
 constexpr uint8_t kPinLoad = 19;   ///< RCLK (latch).
 constexpr uint32_t kSpiHz = 1000000;
 
 // ---------------------------------------------------------------------------
 // Cableado de los displays (8 × 74HC595)
 //
 // Dos displays de 4 dígitos: 8 registros en cascada, un registro por dígito.
 //
 // El orden de los bytes y la asignación de bits dependen del módulo real y no
 // están confirmados en la especificación. Ajustar estas constantes con el
 // módulo en la mano.
 //
 // Dígitos lógicos:
 //   0-3 = display local     (izquierda → derecha).
 //   4-7 = display visitante (izquierda → derecha).
 // ---------------------------------------------------------------------------
 
 /**
  * Orden de envío: el byte i de la trama (i = 0 es el primero que se envía)
  * alimenta al dígito lógico kTxOrder[i].
  *
  * El primer byte enviado acaba en el último integrado de la cascada.
  * Se supone que el primer integrado (el más cercano a SER) es el dígito
  * de más a la izquierda del display local.
  *
  * Por tanto, se envía primero el dígito 7 y al final el dígito 0.
  */
 constexpr uint8_t kTxOrder[8] = {7, 6, 5, 4, 3, 2, 1, 0};
 
 /// Bit de la salida del 74HC595 (0 = QA ... 7 = QH)
 /// que alimenta cada segmento lógico a,b,c,d,e,f,g,dp.
 constexpr uint8_t kSegmentBit[8] = {0, 1, 2, 3, 4, 5, 6, 7};
 
 /// true si el módulo enciende el segmento con nivel bajo (ánodo común / salidas invertidas).
 constexpr bool kInvertOutput = true;
 
 // ---------------------------------------------------------------------------
 // Radio
 // ---------------------------------------------------------------------------
 
 constexpr bool kUseLongRange = false;  ///< Debe coincidir con los marcadores.
 constexpr bool kDebugSerial = true;
 
 }  // namespace cfg
 