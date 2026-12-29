
/**
 * @file ScoreboardLink.h  (marcador)
 * @brief Lógica de protocolo del marcador: emparejamiento, sincronía, puntuación remota.
 *
 * Esta clase contiene todo lo que el marcador hace por radio. La aplicación
 * (Scoreboard.cpp) le entrega la puntuación vigente por puntero y recibe los
 * cambios que llegan del controlador mediante los callbacks de Events.
 *
 * Conceptos clave
 * ---------------
 *  - Tiempo común: reloj del controlador (ms desde su arranque). El
 *    marcador lo estima con ClockSync y lo usa para estampar sus cambios.
 *  - Conflictos: cada puntuación lleva la marca de tiempo común de su último
 *    cambio; prevalece la más reciente. Con marcas iguales y valores distintos
 *    prevalece el valor del marcador.
 *  - Marca pendiente: un cambio hecho sin reloj sincronizado se estampa en
 *    cuanto hay sincronía (ScoreState::stampPending).
 *  - Enlace: se considera activo mientras llegue alguna trama válida del
 *    controlador en los últimos 3 s. Como el HEARTBEAT es unidireccional, el
 *    controlador lo responde con un ACK (ver README, decisión D1).
 */
 #pragma once

 #include <RugbyCommon.h>
 #include <functional>
 
 #include "StatusLeds.h"  // LinkState
 
 /// Puntuación vigente del marcador y su marca de tiempo común.
 struct ScoreState {
   uint8_t value = 0;
   uint32_t stamp = 0;          ///< Tiempo común (ms) del último cambio; 0 = el más antiguo.
   bool stampPending = false;   ///< Hay un cambio sin estampar (aún sin sincronía).
 };
 
 class ScoreboardLink {
  public:
   /// Notificaciones hacia la aplicación (todas se invocan desde loop()).
   struct Events {
     std::function<void(uint8_t value, uint32_t stamp)> onRemoteScore;  ///< Adoptar puntuación remota.
     std::function<void(uint8_t brightness, uint8_t color)> onConfig;   ///< Nuevo brillo/color.
     std::function<void()> onTest;                                      ///< Iniciar parpadeo de prueba.
     std::function<void(const uint8_t* mac)> onPaired;                  ///< Guardar MAC del controlador.
     std::function<void()> onUnpaired;                                  ///< Borrar MAC del controlador.
   };
 
   /// Prepara el enlace. No enciende la radio (eso lo hace start()).
   void begin(uint8_t role, ScoreState* score, const Events& events);
 
   /// Establece la MAC del controlador cargada de la memoria (antes de start()).
   void setPeer(const uint8_t mac[6]);
 
   /// Enciende la radio (modo remoto). @return false si falla ESP-NOW.
   bool start(uint32_t now);
 
   /// Apaga la radio y olvida el estado del enlace (modo local).
   void stop();
 
   bool running() const { return tr_.running(); }
   bool isPaired() const { return paired_; }
 
   /// Abre la ventana de emparejamiento de 30 s.
   void startPairing(uint32_t now);
 
   /// Olvida el emparejamiento por decisión del usuario del marcador.
   void forgetPairing();
 
   /**
    * Avisa de que la puntuación local ha cambiado por una pulsación.
    * La estampa con el tiempo común (o la deja pendiente) y la envía.
    */
   void onLocalScoreChange(uint32_t now);
 
   /// Estado del enlace para los LED de estado.
   LinkState state(uint32_t now) const;
 
   /// Debe llamarse en cada vuelta del bucle principal.
   void loop(uint32_t now);
 
  private:
   bool linkUp(uint32_t now) const;
   uint32_t commonNow(uint32_t now) const { return clock_.toCommon(now); }
 
   void handleFrame(const rugby::RxFrame& f);
   void handlePairReq(const rugby::RxFrame& f, uint32_t now);
   void handleTimeResp(const rugby::RxFrame& f, uint32_t now);
   void handleScore(const rugby::RxFrame& f, uint32_t now);
 
   void sendScore();
   void sendHeartbeat();
   void sendTimeReq(uint32_t now);
   void resolvePendingStamp(uint32_t now);
 
   rugby::EspNowTransport tr_;
   rugby::ClockSync clock_;
   Events events_;
   ScoreState* score_ = nullptr;
   uint8_t role_ = rugby::ROLE_LOCAL;
 
   // Emparejamiento
   bool paired_ = false;
   uint8_t peer_[6] = {0};
   bool pairing_ = false;
   uint32_t pairingUntil_ = 0;
 
   // Estado del enlace
   bool hasCtrlRx_ = false;
   uint32_t lastCtrlRx_ = 0;
   bool wasLinkUp_ = false;
 
   // Temporizadores
   uint32_t nextHeartbeat_ = 0;
   uint32_t nextTimeReq_ = 0;
 
   // Retirada diferida del destino tras un UNPAIR (para que salga el ACK)
   bool removePending_ = false;
   uint8_t removeMac_[6] = {0};
   uint32_t removeAt_ = 0;
 
   // Antirrepetición del TEST (una retransmisión no debe volver a parpadear)
   bool haveLastTest_ = false;
   uint8_t lastTestSeq_ = 0;
 };
 