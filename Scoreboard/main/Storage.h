
/**
 * @file Storage.h  (marcador)
 * @brief Persistencia en memoria no volátil (NVS) del marcador.
 *
 * Se guarda, por rol (local/visitante), la puntuación, la MAC del controlador
 * emparejado, el brillo y el color; y, global, el modo de control. Así los dos
 * marcadores de un mismo juego conservan cada uno sus propios ajustes aunque se
 * intercambien de rol con el selector.
 *
 * Valores de fábrica (NVS vacía): puntuación 0, sin emparejar, brillo 5,
 * color 8 (azul), modo local.
 */
 #pragma once

 #include <stddef.h>
 #include <stdint.h>
 
 class Storage {
  public:
   /// Abre el espacio de nombres. Llamar una vez en setup().
   void begin();
 
   uint8_t loadScore(uint8_t role);
   void saveScore(uint8_t role, uint8_t value);
 
   /// @return true si hay una MAC guardada (y la copia en @p mac).
   bool loadPeer(uint8_t role, uint8_t mac[6]);
   void savePeer(uint8_t role, const uint8_t mac[6]);
   void clearPeer(uint8_t role);
 
   uint8_t loadBrightness(uint8_t role);
   void saveBrightness(uint8_t role, uint8_t level);
   uint8_t loadColor(uint8_t role);
   void saveColor(uint8_t role, uint8_t color);
 
   /// Modo de control: true = remoto, false = local (por defecto).
   bool loadRemoteMode();
   void saveRemoteMode(bool remote);
 
  private:
   /// Compone una clave "<base><rol>" (p. ej. "score1").
   static void makeKey(char* out, size_t size, const char* base, uint8_t role);
 };
 