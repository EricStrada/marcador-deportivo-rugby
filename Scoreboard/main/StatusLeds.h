
/**
 * @file StatusLeds.h  (marcador)
 * @brief LED bicolor (rojo/verde) que indica el estado del enlace por radio.
 *
 *   Local .............. ambos apagados
 *   Sin emparejar ...... rojo intermitente lento
 *   Emparejando ........ rojo y verde alternando (rápido)
 *   Emparejado sin enlace rojo fijo
 *   Enlazado ........... verde fijo
 */
 #pragma once

 #include <stdint.h>
 
 /// Estado del enlace del marcador con el controlador.
 enum class LinkState : uint8_t { Local, Unpaired, Pairing, PairedNoLink, Linked };
 
 class StatusLeds {
  public:
   void begin();
   /// Actualiza las salidas según el estado y el instante actual. Llamar en cada vuelta.
   void update(LinkState state, uint32_t now);
 
  private:
   void write(bool red, bool green);
 };
 