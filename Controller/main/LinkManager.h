
/**
 * @file LinkManager.h  (controlador)
 * @brief Gestión de los dos enlaces (com1 local, com2 visitante) y de la puntuación.
 *
 * Aunque el controlador tiene una sola radio, mantiene dos enlaces lógicos
 * independientes, cada uno con su MAC, su puntuación, su calidad de señal y su
 * estado de coherencia. Esta clase implementa todo el protocolo del lado del
 * controlador; la interfaz de usuario (Controller.cpp) solo consulta estados y
 * da órdenes.
 *
 * Tiempo común: es el tiempo monotónico en milisegundos del controlador,
 * proporcionado por ESP-IDF. Las marcas de tiempo de los cambios hechos aquí
 * utilizan esa misma referencia temporal.
 */
 #pragma once

 #include <RugbyCommon.h>
 
 #include "Storage.h"
 
 /// Resultado de una operación asíncrona (emparejar, probar).
 enum class AsyncResult : uint8_t { Idle, Pending, Ok, Err };
 
 /// Estado completo de un lado (local o visitante).
 struct SideState {
   // Puntuación mostrada
   bool known = false;
   uint8_t value = 0;
   uint32_t stamp = 0;
 
   // Enlace
   bool paired = false;
   uint8_t mac[6] = {0};
   bool hasRx = false;
   uint32_t lastRx = 0;
   int8_t rssi = -127;
   bool wasUp = false;
 
   // Coherencia
   bool sendPending = false;
   bool sendFailed = false;
   bool hbValid = false;
   uint8_t hbValue = 0;
   uint32_t hbRxMs = 0;
   bool mismatching = false;
   uint32_t mismatchSince = 0;
 
   // Protección de autoridad: el controlador debe imponer su puntuación.
   bool controllerAuthorityPending = false;
 
   // Configuración
   bool cfgPending = false;
 };
 
 class LinkManager {
  public:
   /// Carga las MAC y la configuración individual de cada marcador.
   /// connectedMode: true = Conn; false = Auto.
   /// @return false si falla ESP-NOW.
   bool begin(Storage* storage,
              uint8_t brightness0, uint8_t color0,
              uint8_t brightness1, uint8_t color1,
              bool connectedMode);
 
   /// Debe llamarse en cada vuelta del bucle principal.
   void loop(uint32_t now);
 
   // --- Consulta de estado ------------------------------------------------
 
   const SideState& side(uint8_t s) const { return sides_[s]; }
   bool linkUp(uint8_t s, uint32_t now) const;
 
   /// true = Conn, false = Auto.
   bool connectedMode() const { return connectedMode_; }
 
   /**
    * Carácter de calidad de enlace para el menú Con:
    * '-' sin emparejar, '0' emparejado sin respuesta, '1'-'3' por RSSI.
    */
   char signalChar(uint8_t s, uint32_t now) const;
 
   /**
    * true si no se puede garantizar que el marcador muestre lo mismo que el
    * controlador (punto decimal de las unidades): enlace caído o sin emparejar,
    * SCORE sin confirmar o HEARTBEAT distinto durante más de 2 s.
    */
   bool inconsistent(uint8_t s, uint32_t now) const;
 
   // --- Órdenes ------------------------------------------------------------
 
   /// Cambia el modo. Al pasar de Auto a Conn, impone la puntuación del controlador.
   void setConnectedMode(bool connected, uint32_t now);
 
   /// Cambia la puntuación desde el controlador.
   /// En modo Conn también la envía al marcador emparejado.
   void changeScore(uint8_t s, uint8_t value, uint32_t now);
 
   /// Abre la ventana de emparejamiento para un lado (30 s).
   void startPairing(uint8_t s, uint32_t now);
   void cancelPairing();
   AsyncResult pairResult() const { return pairResult_; }
   int8_t pairingSide() const { return pairSide_; }
 
   /// Pide al marcador que haga el parpadeo de prueba.
   void startTest(uint8_t s);
   void resetTestResult() { testResult_ = AsyncResult::Idle; }
   AsyncResult testResult() const { return testResult_; }
 
   /// Olvida el emparejamiento de un lado (envía UNPAIR si hay enlace).
   void forget(uint8_t s, uint32_t now);
 
   /// Guarda y envía el brillo y color del lado indicado.
   void pushConfig(uint8_t s, uint8_t brightness, uint8_t color);
 
  private:
   void handleFrame(const rugby::RxFrame& f);
   void handleResult(const uint8_t* mac, rugby::FrameType type, bool delivered);
   void handlePairAck(const rugby::FrameHeader& h, const rugby::RxFrame& f, uint32_t now);
   void onHeartbeat(uint8_t s, uint8_t value, uint32_t stamp, uint32_t now);
   void onRemoteScore(uint8_t s, uint8_t value, uint32_t stamp);
 
   void sendScore(uint8_t s);
   void sendConfig(uint8_t s);
   void imposeControllerScore(uint8_t s, uint32_t now);
 
   int8_t findSideByMac(const uint8_t* mac) const;
   bool macInUse(const uint8_t* mac) const;

   rugby::EspNowTransport tr_;
   Storage* storage_ = nullptr;
   SideState sides_[2];
 
   // true = conectado (Conn); false = autónomo (Auto).
   bool connectedMode_ = true;
 
   // Configuración individual: índice 0 = local, índice 1 = visitante.
   uint8_t cfgBrightness_[2] = {
       rugby::kDefaultBrightnessLevel,
       rugby::kDefaultBrightnessLevel
   };
 
   uint8_t cfgColor_[2] = {
       rugby::kDefaultColor,
       rugby::kDefaultColor
   };
 
   // Emparejamiento en curso
   AsyncResult pairResult_ = AsyncResult::Idle;
   int8_t pairSide_ = -1;
   uint32_t pairUntil_ = 0;
   uint32_t nextPairReq_ = 0;

   // Unpair
   void clearPairing(uint8_t s);
   void flushPendingRemove();

   // Retirada diferida del peer tras recibir un UNPAIR (para que salga el ACK)
   bool removePending_ = false;
   uint8_t removeMac_[6] = {0};
   uint32_t removeAt_ = 0;
 
   // Test en curso
   AsyncResult testResult_ = AsyncResult::Idle;
   int8_t testSide_ = -1;
 };
 