
/**
 * @file EspNowTransport.h
 * @brief Capa de transporte sobre ESP-NOW con envío fiable (ACK + reintentos).
 *
 * Responsabilidades:
 *  - Inicializar la radio (modo STA, canal fijo, potencia máxima, LR opcional).
 *  - Recibir tramas en el contexto de la tarea Wi-Fi SIN procesarlas: solo se
 *    encolan en un búfer circular. El procesado ocurre en loop(), en el
 *    contexto del bucle principal, donde es seguro usar el resto del código.
 *  - Asignar número de secuencia a cada trama enviada.
 *  - Para los tipos fiables (SCORE, CONFIG, TEST, UNPAIR): guardar la trama,
 *    reintentarla hasta 3 veces cada 100 ms y notificar el resultado
 *    (entregada / fallida) cuando llega el ACK o se agotan los reintentos.
 *
 * Política de sustitución: si se envía una trama fiable del mismo tipo al mismo
 * destino mientras la anterior sigue sin confirmar, la nueva SUSTITUYE a la
 * anterior (gana siempre el último valor; no tiene sentido reintentar un
 * SCORE obsoleto). El resultado solo se notifica para la última.
 *
 * Esta clase no conoce el significado de las tramas: los ACK de las tramas
 * recibidas los emite la aplicación con sendAck() tras decidir si el emisor es
 * de confianza (MAC y rol correctos).
 */
 #pragma once

 #include <stddef.h>
 #include <stdint.h>
 #include <functional>
 #include <utility>
 
 #include <esp_now.h>
 #include "freertos/FreeRTOS.h"
 
 #include "protocol.h"
 
 namespace rugby {
 
 /// Trama recibida, ya copiada fuera del contexto de la tarea Wi-Fi.
 struct RxFrame {
   uint8_t mac[6];            ///< MAC del emisor.
   int8_t rssi;               ///< Potencia de señal de la trama (dBm).
   uint8_t len;               ///< Longitud válida de data.
   uint8_t data[kMaxFrameSize];
 };
 
 class EspNowTransport {
  public:
   /// Se invoca desde loop() por cada trama válida (versión correcta), ACK incluidos.
   using FrameHandler = std::function<void(const RxFrame&)>;
 
   /// Se invoca desde loop() al resolverse un envío fiable.
   using ResultHandler = std::function<void(const uint8_t* mac, FrameType type, bool delivered)>;
 
   /**
    * Enciende la radio y arranca ESP-NOW.
    * @param channel    canal Wi-Fi (1-13).
    * @param longRange  activa el modo Long Range (debe estar activo en ambos extremos).
    * @return false si falla la inicialización.
    */
   bool begin(uint8_t channel, bool longRange);
 
   /// Apaga ESP-NOW y la radio Wi-Fi (modo de control local del marcador).
   void end();
 
   bool running() const { return running_; }
 
   void onFrame(FrameHandler handler) { frameHandler_ = std::move(handler); }
   void onResult(ResultHandler handler) { resultHandler_ = std::move(handler); }
 
   /// Registra un destino. Es idempotente.
   bool addPeer(const uint8_t* mac);
 
   /// Elimina un destino (y cancela sus envíos pendientes).
   void removePeer(const uint8_t* mac);
 
   /**
    * Envía una trama. La trama debe empezar por un FrameHeader con el tipo y el
    * rol ya rellenados (ver initFrame()); aquí se fijan versión y secuencia.
    * Si el tipo es fiable, queda pendiente de ACK con reintentos.
    * @return false si no se pudo aceptar el envío.
    */
   bool send(const uint8_t* mac, void* frame, size_t len);
 
   /// Envía un ACK (sin reintentos) confirmando la secuencia indicada.
   void sendAck(const uint8_t* mac, uint8_t role, uint8_t ackedSeq);
 
   /// Procesa las tramas recibidas y los reintentos. Llamar en cada vuelta del bucle.
   void loop(uint32_t now);
 
   /// MAC de broadcast (FF:FF:FF:FF:FF:FF).
   static const uint8_t* broadcastMac();
 
  private:
   struct Pending {
     bool used;
     uint8_t mac[6];
     uint8_t type;
     uint8_t seq;
     uint8_t len;
     uint8_t retriesLeft;
     uint32_t nextAt;
     uint8_t data[kMaxFrameSize];
   };
 
   static constexpr uint8_t kMaxPending = 6;
   static constexpr uint8_t kRxQueueSize = 16;
 
   // Callback de recepción utilizado por ESP-IDF 4.4.5.
   static void onRecvStatic(const uint8_t* mac, const uint8_t* data, int len);
 
   void enqueue(const uint8_t* mac, int8_t rssi, const uint8_t* data, int len);
   bool dequeue(RxFrame& out);
   void handleAck(const uint8_t* mac, uint8_t ackedSeq);
   void rawSend(const uint8_t* mac, const uint8_t* data, size_t len);
 
   static EspNowTransport* instance_;  // la callback de ESP-NOW no admite contexto
 
   bool running_ = false;
   uint8_t nextSeq_ = 1;
   FrameHandler frameHandler_;
   ResultHandler resultHandler_;
   Pending pending_[kMaxPending] = {};
 
   // Búfer circular entre la tarea Wi-Fi (productor) y loop() (consumidor).
   RxFrame queue_[kRxQueueSize];
   volatile uint8_t qHead_ = 0;
   volatile uint8_t qTail_ = 0;
   portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
 };
 
 }  // namespace rugby
 