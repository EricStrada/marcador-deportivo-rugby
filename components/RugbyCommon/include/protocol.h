
/**
 * @file protocol.h
 * @brief Protocolo de comunicación ESP-NOW y parámetros de tiempo compartidos.
 *
 * Este archivo es la única fuente de verdad sobre el formato de las tramas
 * entre el marcador y el controlador (especificación, apartado 4.5) y sobre los
 * parámetros de tiempo (apartado 4.6). Los dos proyectos lo incluyen, de modo
 * que un cambio aquí se propaga a ambos.
 *
 * Reglas de diseño del protocolo:
 *  - Todas las tramas empiezan por una cabecera de 4 bytes (FrameHeader).
 *  - Las estructuras son "packed" (sin relleno) para que el tamaño en el aire
 *    sea el mínimo y el mismo en los dos extremos.
 *  - Las tramas SCORE, SCORE_FORCE, CONFIG, TEST y UNPAIR son fiables:
 *    el receptor responde con ACK y el emisor reintenta (ver EspNowTransport).
 *  - SCORE respeta la comparación de marcas de tiempo.
 *  - SCORE_FORCE impone la puntuación enviada por el controlador, aunque el
 *    marcador tenga una marca de tiempo posterior. Solo debe utilizarse cuando
 *    el controlador tenga autoridad sobre la puntuación.
 *  - Nunca se debe hacer un cast directo del búfer recibido a una estructura
 *    (podría estar desalineado): usar parseFrame(), que copia con memcpy.
 */
 #pragma once

 #include <stddef.h>
 #include <stdint.h>
 #include <string.h>
 
 namespace rugby {
 
 // ---------------------------------------------------------------------------
 // Constantes generales
 // ---------------------------------------------------------------------------
 
 /// Versión del protocolo. Las tramas con otra versión se descartan.
 constexpr uint8_t PROTOCOL_VERSION = 1;
 
 /// Canal Wi-Fi fijo de ESP-NOW (1-13). Debe ser el mismo en todos los equipos.
 constexpr uint8_t RADIO_CHANNEL = 1;
 
 /// Rol de un marcador: el local es el enlace com1 y el visitante el com2.
 constexpr uint8_t ROLE_LOCAL = 1;
 constexpr uint8_t ROLE_VISITOR = 2;
 
 /// Puntuación máxima admitida (tres dígitos: 0-199).
 constexpr uint8_t MAX_SCORE = 199;
 
 /// Tamaño máximo de una trama propia (bytes). Sobra margen respecto a ESP-NOW (250).
 constexpr size_t kMaxFrameSize = 16;
 
 // ---------------------------------------------------------------------------
 // Parámetros de tiempo (apartado 4.6 de la especificación)
 // ---------------------------------------------------------------------------
 namespace timing {
 
 constexpr uint32_t kDebounceMs = 25;             ///< Antirrebote de pulsadores y selectores.
 constexpr uint32_t kLongPressMs = 2000;          ///< Pulsación larga (menú, cero, olvidar, rCo).
 constexpr uint32_t kModePressMs = 5000;          ///< Cambio local/remoto con Emparejar.
 constexpr uint32_t kHeartbeatMs = 1000;          ///< Periodo del HEARTBEAT del marcador.
 constexpr uint32_t kLinkTimeoutMs = 3000;        ///< Sin tramas durante este tiempo = enlace caído.
 constexpr uint8_t kRetryCount = 3;               ///< Reintentos de una trama fiable.
 constexpr uint32_t kRetryIntervalMs = 100;       ///< Intervalo entre reintentos.
 constexpr uint32_t kClockSyncMs = 30000;         ///< Periodo de sincronización de reloj ya sincronizado.
 constexpr uint32_t kClockSyncRetryMs = 1000;     ///< Periodo de TIME_REQ mientras no hay sincronía.
 constexpr uint32_t kClockJumpMs = 1000;          ///< Salto de reloj que indica reinicio del controlador.
 constexpr uint32_t kInconsistentAfterMs = 2000;  ///< Valor distinto al mostrado → inconsistente.
 constexpr uint32_t kPairingWindowMs = 30000;     ///< Ventana de emparejamiento.
 constexpr uint32_t kPairReqPeriodMs = 500;       ///< Periodo del PAIR_REQ por broadcast.
 constexpr uint32_t kMenuTimeoutMs = 30000;       ///< Salida automática de los menús.
 constexpr uint32_t kDisplayBlinkMs = 500;        ///< Parpadeo de los displays del controlador.
 constexpr uint32_t kLedSlowBlinkMs = 1000;       ///< Parpadeo lento del LED de estado (sin emparejar).
 constexpr uint32_t kLedFastBlinkMs = 250;        ///< Parpadeo rápido de los LED de estado (emparejando).
 constexpr uint32_t kNvsSaveDelayMs = 1000;       ///< Guardado diferido de brillo y color.
 
 }  // namespace timing
 
 // ---------------------------------------------------------------------------
 // Tipos de trama
 // ---------------------------------------------------------------------------
 
 enum class FrameType : uint8_t {
   PairReq = 1,     ///< Controlador → marcador (broadcast): "¿quién es el rol N?".
   PairAck = 2,     ///< Marcador → controlador: "soy yo".
   Score = 3,       ///< Ambos sentidos: valor y marca de tiempo común. Fiable.
   Ack = 4,         ///< Ambos sentidos: confirma la secuencia indicada.
   Heartbeat = 5,   ///< Marcador → controlador cada 1 s: valor y marca de tiempo.
   TimeReq = 6,     ///< Marcador → controlador: tiempo local t1.
   TimeResp = 7,    ///< Controlador → marcador: t1 devuelto + tiempo común.
   Config = 8,      ///< Controlador → marcador: brillo y color. Fiable.
   Test = 9,        ///< Controlador → marcador: parpadear 3 veces. Fiable.
   TestAck = 10,    ///< Marcador → controlador: el test se ha iniciado.
   Unpair = 11,     ///< Ambos sentidos: "olvida el emparejamiento". Fiable.
   ScoreForce = 12  ///< Controlador → marcador: impone la puntuación. Fiable.
 };
 
 /// @return true si la trama exige ACK y el emisor debe reintentar.
 inline bool isReliable(FrameType t) {
   return t == FrameType::Score ||
          t == FrameType::ScoreForce ||
          t == FrameType::Config ||
          t == FrameType::Test ||
          t == FrameType::Unpair;
 }
 
 // ---------------------------------------------------------------------------
 // Estructuras de trama (sin relleno)
 // ---------------------------------------------------------------------------
 
 /// Cabecera común de todas las tramas.
 struct __attribute__((packed)) FrameHeader {
   uint8_t version;  ///< PROTOCOL_VERSION.
   uint8_t type;     ///< FrameType.
   uint8_t role;     ///< ROLE_LOCAL o ROLE_VISITOR.
   uint8_t seq;      ///< Número de secuencia (lo asigna EspNowTransport al enviar).
 };
 
 /// Tramas sin contenido: PairReq, PairAck, Test, TestAck, Unpair.
 struct __attribute__((packed)) SimpleFrame {
   FrameHeader h;
 };
 
 /// Score y Heartbeat: valor 0-199 y marca de tiempo común (ms) de su último cambio.
 struct __attribute__((packed)) ScoreFrame {
   FrameHeader h;
   uint8_t value;
   uint32_t stamp;
 };
 
 /// Ack: secuencia confirmada.
 struct __attribute__((packed)) AckFrame {
   FrameHeader h;
   uint8_t ackedSeq;
 };
 
 /// TimeReq: tiempo local del marcador en el instante del envío (t1).
 struct __attribute__((packed)) TimeReqFrame {
   FrameHeader h;
   uint32_t t1;
 };
 
 /// TimeResp: t1 devuelto tal cual + tiempo común del controlador al responder.
 struct __attribute__((packed)) TimeRespFrame {
   FrameHeader h;
   uint32_t t1;
   uint32_t masterTime;
 };
 
 /// Config: nivel de brillo (1-10) e índice de color (1-8).
 struct __attribute__((packed)) ConfigFrame {
   FrameHeader h;
   uint8_t brightness;
   uint8_t color;
 };
 
 static_assert(sizeof(FrameHeader) == 4, "Cabecera: 4 bytes");
 static_assert(sizeof(ScoreFrame) == 9, "ScoreFrame: 9 bytes");
 static_assert(sizeof(TimeRespFrame) == 12, "TimeRespFrame: 12 bytes");
 static_assert(sizeof(TimeRespFrame) <= kMaxFrameSize, "Trama mayor que kMaxFrameSize");
 
 // ---------------------------------------------------------------------------
 // Utilidades
 // ---------------------------------------------------------------------------
 
 /**
  * Inicializa una trama a cero y rellena versión, tipo y rol.
  * El número de secuencia lo fija el transporte al enviar.
  */
 template <typename T>
 inline void initFrame(T& frame, FrameType type, uint8_t role) {
   memset(&frame, 0, sizeof(T));
   frame.h.version = PROTOCOL_VERSION;
   frame.h.type = static_cast<uint8_t>(type);
   frame.h.role = role;
 }
 
 /**
  * Copia una trama recibida a una estructura local.
  * @return false si el búfer es más corto que la estructura.
  */
 template <typename T>
 inline bool parseFrame(const uint8_t* data, size_t len, T& out) {
   if (len < sizeof(T)) return false;
   memcpy(&out, data, sizeof(T));
   return true;
 }
 
 /// Compara dos direcciones MAC de 6 bytes.
 inline bool macEqual(const uint8_t* a, const uint8_t* b) {
   return memcmp(a, b, 6) == 0;
 }
 
 }  // namespace rugby
 