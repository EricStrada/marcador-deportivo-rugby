
/**
 * @file LedDisplay.h  (marcador)
 * @brief Visualización de la puntuación en la tira WS2812B (3 dígitos, 16 segmentos).
 *
 * La clase mantiene un mapa de 16 bits (un bit por segmento de la cadena) y lo
 * pinta con el color y brillo vigentes. Solo actualiza la tira cuando algo
 * cambia.
 *
 * Reglas de visualización (apartado "Visualización"):
 *  - Unidades: siempre encendidas.
 *  - Decenas: encendidas si valor ≥ 10 (y siempre si hay centena, p. ej. 105).
 *  - Centenas: dos segmentos (superior e inferior) que forman el "1" si valor ≥ 100.
 */
 #pragma once

 #include <stdint.h>
 
 class LedDisplay {
  public:
   /// Inicializa el controlador RMT y pinta la tira apagada. Llamar en setup().
   void begin(uint8_t brightnessLevel, uint8_t colorIndex);
 
   void setBrightnessLevel(uint8_t level);  ///< Nivel 1-10; se refleja inmediatamente.
   void setColor(uint8_t colorIndex);       ///< Índice 1-8; repinta lo que hubiera.
 
   void showScore(uint8_t value);           ///< Puntuación 0-199.
   void showBrightnessPage(uint8_t level);  ///< Menú de brillo: nivel 1-10.
   void showColorPage(uint8_t colorIndex);  ///< Menú de color: "C" + índice.
   void showAll(bool on);                   ///< Todos los segmentos encendidos/apagados (test).
 
  private:
   /// Representación RGB de un LED WS2812B.
   struct Pixel {
     uint8_t r;
     uint8_t g;
     uint8_t b;
   };
 
   /// Convierte las máscaras de 7 segmentos de cada dígito en el mapa de la cadena y pinta.
   void setPattern(bool hundreds, uint8_t tensMask, uint8_t unitsMask);
   void paint();
 
   Pixel leds_[64] = {};
   Pixel color_ = {0, 0, 255};
   uint8_t brightness_ = 255;
   uint16_t segBits_ = 0; // bit k = segmento de la posición k de la cadena encendido
 };
 