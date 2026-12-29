/**
 * @file Storage.h  (controlador)
 * @brief Persistencia NVS del controlador: MAC, brillo, color y modo.
 *
 * Las puntuaciones NO se guardan: tras un reinicio el controlador las recupera
 * de los marcadores cuando funciona en modo conectado.
 */
 #pragma once

 #include <stdint.h>
 
 class Storage {
  public:
   void begin();
 
   /// @param side 0 = local (COM1), 1 = visitante (COM2).
   bool loadMac(uint8_t side, uint8_t mac[6]);
   void saveMac(uint8_t side, const uint8_t mac[6]);
   void clearMac(uint8_t side);
 
   /// Brillo individual de cada marcador (1-10).
   uint8_t loadBrightness(uint8_t side);
   void saveBrightness(uint8_t side, uint8_t level);
 
   /// Color individual de cada marcador (1-8).
   uint8_t loadColor(uint8_t side);
   void saveColor(uint8_t side, uint8_t color);
 
   /**
    * Modo de funcionamiento:
    * true  = conectado (Conn).
    * false = autónomo (Auto).
    *
    * Por defecto: conectado.
    */
   bool loadConnectedMode();
   void saveConnectedMode(bool connected);
 };