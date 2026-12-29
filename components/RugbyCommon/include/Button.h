
/**
 * @file Button.h
 * @brief Pulsador/selector con antirrebote y detección de pulsaciones largas.
 *
 * Pensado para entradas con pull-up interno y activas a nivel bajo (pulsado =
 * GND), como todos los pulsadores y selectores del proyecto. No bloquea: se
 * llama a update() en cada vuelta del bucle principal.
 *
 * Modelo de eventos
 * -----------------
 *  - pressedEdge() y releasedEdge() son verdaderos solo durante la vuelta del
 *    bucle en la que update() detectó el flanco. No hay eventos "viejos".
 *  - crossed() devuelve true una sola vez por pulsación cuando se alcanza el
 *    umbral indicado, sin esperar a soltar. Se pueden vigilar varios umbrales
 *    a la vez usando distintos "slots" (p. ej. 2 s y 5 s en Emparejar).
 *  - consume() marca la pulsación en curso como ya tratada: al soltar,
 *    releasedEdge() devolverá false. Sirve para las acciones que se ejecutan al
 *    cumplirse el tiempo y no deben repetirse al soltar.
 *
 * Ejemplo (acción corta al soltar, acción larga a los 2 s):
 * @code
 *   btn.update(now);
 *   if (btn.crossed(now, 2000)) { accionLarga(); btn.consume(); }
 *   else if (btn.releasedEdge())     { accionCorta(); }
 * @endcode
 */
 #pragma once

 #include <stdint.h>
 #include "driver/gpio.h"
 
 namespace rugby {
 
 class Button {
  public:
   /**
    * Configura el pin con pull-up y lee el estado inicial.
    * Si el pulsador ya está pulsado al arrancar, esa pulsación se da por
    * consumida (no generará acción al soltar).
    */
   void begin(uint8_t pin, uint32_t debounceMs = 25);
 
   /// Muestrea el pin y actualiza flancos. Llamar en cada vuelta del bucle.
   void update(uint32_t now);
 
   /// Estado estable (ya filtrado) del pulsador: true = pulsado.
   bool isDown() const { return stable_; }
 
   /// Flanco de pulsación detectado en el último update().
   bool pressedEdge() const { return pressedEvt_; }
 
   /// Flanco de suelta detectado en el último update() (false si la pulsación fue consumida).
   bool releasedEdge() const { return releasedEvt_; }
 
   /// Tiempo que lleva pulsado (0 si no está pulsado).
   uint32_t heldMs(uint32_t now) const { return stable_ ? now - pressStart_ : 0; }
 
   /// Duración de la última pulsación completada.
   uint32_t lastHoldMs() const { return lastHold_; }
 
   /**
    * Devuelve true una única vez por pulsación, al alcanzar @p thresholdMs.
    * @param slot  0-3; distingue umbrales distintos sobre la misma pulsación.
    */
   bool crossed(uint32_t now, uint32_t thresholdMs, uint8_t slot = 0);
 
   /// Marca la pulsación en curso como tratada (ver descripción de la clase).
   void consume() { consumed_ = true; }
 
  private:
   uint8_t pin_ = 0;
   uint32_t debounceMs_ = 25;
   bool raw_ = false;      // última lectura sin filtrar
   bool stable_ = false;   // estado filtrado
   bool pressedEvt_ = false;
   bool releasedEvt_ = false;
   bool consumed_ = false;
   uint8_t crossedMask_ = 0;
   uint32_t rawChange_ = 0;   // instante del último cambio de la lectura cruda
   uint32_t pressStart_ = 0;  // instante en que empezó la pulsación
   uint32_t lastHold_ = 0;
 };
 
 }  // namespace rugby
 