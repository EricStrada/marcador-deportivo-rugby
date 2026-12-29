
#include "ScoreboardLink.h"

#include "config.h"

#include <esp_timer.h>
#include <esp_log.h>
#include <stdio.h>
#include <string.h>

using namespace rugby;

// ---------------------------------------------------------------------------
// Diagnóstico serie
// ---------------------------------------------------------------------------

static const char* TAG = "ScoreLink";

/// Devuelve el nombre legible de un tipo de trama.
static const char* frameTypeName(FrameType type) {
  switch (type) {
    case FrameType::PairReq: return "PAIR_REQ";
    case FrameType::PairAck: return "PAIR_ACK";
    case FrameType::Score: return "SCORE";
    case FrameType::ScoreForce: return "SCORE_FORCE";
    case FrameType::Ack: return "ACK";
    case FrameType::Heartbeat: return "HEARTBEAT";
    case FrameType::TimeReq: return "TIME_REQ";
    case FrameType::TimeResp: return "TIME_RESP";
    case FrameType::Config: return "CONFIG";
    case FrameType::Test: return "TEST";
    case FrameType::TestAck: return "TEST_ACK";
    case FrameType::Unpair: return "UNPAIR";
    default: return "DESCONOCIDO";
  }
}

/// Convierte una MAC de 6 bytes en una cadena legible.
static void formatMac(const uint8_t* mac, char* output) {
  snprintf(output, 18,
           "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2],
           mac[3], mac[4], mac[5]);
}

/// Registra una trama recibida y sus datos principales.
static void logReceivedFrame(const RxFrame& f, FrameType type,
                             const FrameHeader& h) {
  if (!cfg::kDebugSerial) return;

  char mac[18];
  formatMac(f.mac, mac);

  ESP_LOGI(TAG, "RX %s desde %s (rol=%u seq=%u len=%u)",
           frameTypeName(type), mac, h.role, h.seq, f.len);

  switch (type) {
    case FrameType::Score:
    case FrameType::ScoreForce:
    case FrameType::Heartbeat: {
      ScoreFrame s;
      if (parseFrame(f.data, f.len, s)) {
        ESP_LOGI(TAG, "  puntuacion=%u marca=%lu",
                 s.value, (unsigned long)s.stamp);
      }
      break;
    }

    case FrameType::Config: {
      ConfigFrame c;
      if (parseFrame(f.data, f.len, c)) {
        ESP_LOGI(TAG, "  brillo=%u color=%u",
                 c.brightness, c.color);
      }
      break;
    }

    case FrameType::TimeReq: {
      TimeReqFrame t;
      if (parseFrame(f.data, f.len, t)) {
        ESP_LOGI(TAG, "  t1=%lu", (unsigned long)t.t1);
      }
      break;
    }

    case FrameType::TimeResp: {
      TimeRespFrame t;
      if (parseFrame(f.data, f.len, t)) {
        ESP_LOGI(TAG, "  t1=%lu tiempo_controlador=%lu",
                 (unsigned long)t.t1,
                 (unsigned long)t.masterTime);
      }
      break;
    }

    case FrameType::Ack: {
      AckFrame a;
      if (parseFrame(f.data, f.len, a)) {
        ESP_LOGI(TAG, "  secuencia_confirmada=%u", a.ackedSeq);
      }
      break;
    }

    default:
      break;
  }
}

/// Registra el resultado de intentar poner una trama en el transporte.
static void logSendResult(const uint8_t* mac, FrameType type, bool accepted) {
  if (!cfg::kDebugSerial) return;

  char address[18];
  formatMac(mac, address);

  if (accepted) {
    ESP_LOGI(TAG, "TX %s hacia %s: aceptada por transporte",
             frameTypeName(type), address);
  } else {
    ESP_LOGE(TAG, "TX %s hacia %s: envio rechazado",
             frameTypeName(type), address);
  }
}

// ---------------------------------------------------------------------------
// Tiempo
// ---------------------------------------------------------------------------

/// Tiempo monotónico del marcador, expresado en milisegundos.
static uint32_t nowMs() {
  return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

/// Compara marcas de tiempo teniendo en cuenta el desbordamiento de uint32_t.
static bool timestampAtLeast(uint32_t candidate, uint32_t reference) {
  return static_cast<int32_t>(candidate - reference) >= 0;
}

// ---------------------------------------------------------------------------
// Ciclo de vida
// ---------------------------------------------------------------------------

void ScoreboardLink::begin(uint8_t role, ScoreState* score, const Events& events) {
  role_ = role;
  score_ = score;
  events_ = events;

  tr_.onFrame([this](const RxFrame& f) {
    handleFrame(f);
  });

  // Resultados de envío: ACK de aplicación recibido o reintentos agotados.
  // No equivale a la confirmación inmediata de envío de la radio.
  tr_.onResult([this](const uint8_t* mac, FrameType type, bool delivered) {
    if (cfg::kDebugSerial) {
      char address[18];
      formatMac(mac, address);
      if (delivered) ESP_LOGI(TAG, "ACK recibido: %s hacia %s", frameTypeName(type), address);
      else           ESP_LOGE(TAG, "Sin ACK tras reintentos: %s hacia %s", frameTypeName(type), address);
    }

    // UNPAIR iniciado por el marcador: resuelto (con o sin ACK) → retirar el peer.
    if (type == FrameType::Unpair && removePending_ && macEqual(mac, removeMac_)) {
      tr_.removePeer(removeMac_);
      removePending_ = false;
    }
  });

  // Los resultados de envío no requieren acción funcional en el marcador:
  // si un SCORE falla, el HEARTBEAT permite al controlador reconciliar.
}

void ScoreboardLink::setPeer(const uint8_t mac[6]) {
  memcpy(peer_, mac, 6);
  paired_ = true;

  if (cfg::kDebugSerial) {
    char address[18];
    formatMac(peer_, address);
    ESP_LOGI(TAG, "Controlador recuperado de memoria: %s", address);
  }
}

bool ScoreboardLink::start(uint32_t now) {
  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "Iniciando radio ESP-NOW");
  }

  if (!tr_.begin(RADIO_CHANNEL, cfg::kUseLongRange)) {
    if (cfg::kDebugSerial) {
      ESP_LOGE(TAG, "Error al iniciar ESP-NOW");
    }
    return false;
  }

  if (paired_) {
    if (!tr_.addPeer(peer_)) {
      if (cfg::kDebugSerial) {
        char address[18];
        formatMac(peer_, address);
        ESP_LOGE(TAG, "No se pudo registrar el peer %s", address);
      }
    }
  }

  clock_.reset();
  hasCtrlRx_ = false;
  wasLinkUp_ = false;
  pairing_ = false;
  nextTimeReq_ = now;  // primera medición de reloj inmediata
  nextHeartbeat_ = now;

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "Radio ESP-NOW iniciada");
  }

  return true;
}

void ScoreboardLink::stop() {
  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "Deteniendo radio y enlace");
  }

  tr_.end();
  clock_.reset();
  hasCtrlRx_ = false;
  wasLinkUp_ = false;
  pairing_ = false;
  removePending_ = false;
}

void ScoreboardLink::startPairing(uint32_t now) {
  if (!tr_.running()) {
    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "No se puede emparejar: radio apagada");
    }
    return;
  }

  pairing_ = true;
  pairingUntil_ = now + timing::kPairingWindowMs;

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "Ventana de emparejamiento abierta (%u ms): esperando PAIR_REQ",
             (unsigned)timing::kPairingWindowMs);
  }
}

void ScoreboardLink::forgetPairing() {
  if (!paired_) {
    if (cfg::kDebugSerial) {
      ESP_LOGI(TAG, "Solicitud de olvido: no habia controlador emparejado");
    }
    return;
  }

  if (cfg::kDebugSerial) {
    char address[18];
    formatMac(peer_, address);
    ESP_LOGI(TAG, "Olvidando controlador %s", address);
  }

  // Avisar al controlador (fiable, con reintentos) aunque el enlace esté caído.
  if (tr_.running()) {
    SimpleFrame f;
    initFrame(f, FrameType::Unpair, role_);

    const bool accepted = tr_.send(peer_, &f, sizeof(f));
    logSendResult(peer_, FrameType::Unpair, accepted);

    // El peer se retira al resolverse el UNPAIR (ver onResult en begin());
    // el temporizador de loop() actúa como red de seguridad.
    memcpy(removeMac_, peer_, 6);
    removePending_ = true;
    removeAt_ = nowMs() + 600;   // > 3 reintentos × 100 ms
  }

  paired_ = false;
  hasCtrlRx_ = false;
  wasLinkUp_ = false;
  clock_.reset();

  if (events_.onUnpaired) events_.onUnpaired();   // borra la MAC de NVS
}

// ---------------------------------------------------------------------------
// Estado
// ---------------------------------------------------------------------------

bool ScoreboardLink::linkUp(uint32_t now) const {
  return paired_ && hasCtrlRx_ &&
       static_cast<int32_t>(now - lastCtrlRx_) < static_cast<int32_t>(timing::kLinkTimeoutMs);
}

LinkState ScoreboardLink::state(uint32_t now) const {
  if (!tr_.running()) return LinkState::Local;
  if (pairing_) return LinkState::Pairing;
  if (!paired_) return LinkState::Unpaired;
  return linkUp(now) ? LinkState::Linked : LinkState::PairedNoLink;
}

// ---------------------------------------------------------------------------
// Envíos
// ---------------------------------------------------------------------------

void ScoreboardLink::sendScore() {
  if (!paired_) return;

  ScoreFrame f;
  initFrame(f, FrameType::Score, role_);
  f.value = score_->value;
  f.stamp = score_->stamp;

  const bool accepted = tr_.send(peer_, &f, sizeof(f));
  logSendResult(peer_, FrameType::Score, accepted);

  if (cfg::kDebugSerial && accepted) {
    ESP_LOGI(TAG, "  puntuacion=%u marca=%lu",
             f.value, (unsigned long)f.stamp);
  }
}

void ScoreboardLink::sendHeartbeat() {
  ScoreFrame f;
  initFrame(f, FrameType::Heartbeat, role_);
  f.value = score_->value;
  f.stamp = score_->stamp;

  const bool accepted = tr_.send(peer_, &f, sizeof(f));
  logSendResult(peer_, FrameType::Heartbeat, accepted);

  if (cfg::kDebugSerial && accepted) {
    ESP_LOGI(TAG, "  puntuacion=%u marca=%lu",
             f.value, (unsigned long)f.stamp);
  }
}

void ScoreboardLink::sendTimeReq(uint32_t now) {
  TimeReqFrame f;
  initFrame(f, FrameType::TimeReq, role_);
  f.t1 = now;

  const bool accepted = tr_.send(peer_, &f, sizeof(f));
  logSendResult(peer_, FrameType::TimeReq, accepted);

  if (cfg::kDebugSerial && accepted) {
    ESP_LOGI(TAG, "  t1=%lu", (unsigned long)f.t1);
  }
}

void ScoreboardLink::onLocalScoreChange(uint32_t now) {
  if (!tr_.running()) return;

  if (clock_.isSynced()) {
    // Con reloj sincronizado (aunque el enlace esté caído, el offset sigue valiendo).
    score_->stamp = commonNow(now);
    score_->stampPending = false;
    sendScore();
  } else {
    // Sin sincronía: se estampará en cuanto la haya (ver resolvePendingStamp).
    score_->stampPending = true;

    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "Cambio de puntuacion pendiente: reloj sin sincronizar");
    }
  }
}

void ScoreboardLink::resolvePendingStamp(uint32_t now) {
  if (!score_->stampPending || !clock_.isSynced()) return;

  score_->stamp = commonNow(now);
  score_->stampPending = false;

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "Estampando cambio pendiente: valor=%u marca=%lu",
             score_->value, (unsigned long)score_->stamp);
  }

  sendScore();
}

// ---------------------------------------------------------------------------
// Recepción
// ---------------------------------------------------------------------------

void ScoreboardLink::handleFrame(const RxFrame& f) {
  const uint32_t now = nowMs();

  FrameHeader h;
  if (!parseFrame(f.data, f.len, h)) {
    if (cfg::kDebugSerial) {
      char address[18];
      formatMac(f.mac, address);
      ESP_LOGE(TAG, "Trama no valida desde %s (longitud=%u)",
               address, f.len);
    }
    return;
  }

  const FrameType type = static_cast<FrameType>(h.type);

  logReceivedFrame(f, type, h);

  if (h.role != role_) {
    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "Trama ignorada: rol recibido=%u, rol propio=%u",
               h.role, role_);
    }
    return;  // solo tramas de mi rol
  }

  if (type == FrameType::PairReq) {
    handlePairReq(f, now);
    return;
  }

  // Todo lo demás solo se acepta de mi controlador emparejado.
  if (!paired_ || !macEqual(f.mac, peer_)) {
    if (cfg::kDebugSerial) {
      char address[18];
      formatMac(f.mac, address);
      ESP_LOGW(TAG, "Trama %s ignorada: origen no emparejado (%s)",
               frameTypeName(type), address);
    }
    return;
  }

  lastCtrlRx_ = now;
  hasCtrlRx_ = true;

  switch (type) {
    case FrameType::Ack:
      break;  // el transporte ya ha cerrado el envío pendiente; cuenta como señal de vida

    case FrameType::TimeResp:
      handleTimeResp(f, now);
      break;

    case FrameType::Score:
      handleScore(f, now);
      break;

    case FrameType::ScoreForce: {
      ScoreFrame s;

      if (!parseFrame(f.data, f.len, s)) {
        if (cfg::kDebugSerial) {
          ESP_LOGE(TAG, "SCORE_FORCE recibida con contenido no valido");
        }
        break;
      }

      // Se confirma la recepción aunque el valor resulte inválido.
      tr_.sendAck(peer_, role_, s.h.seq);

      // La puntuación debe estar dentro del rango permitido.
      if (s.value > MAX_SCORE) {
        if (cfg::kDebugSerial) {
          ESP_LOGE(TAG,
                    "SCORE_FORCE descartada: valor fuera de rango (%u)",
                    s.value);
        }
        break;
      }

      // SCORE_FORCE representa una orden explícita del controlador:
      // prevalece siempre, independientemente de la marca local.
      if (cfg::kDebugSerial) {
        ESP_LOGW(TAG,
                  "SCORE_FORCE: imponiendo puntuacion %u -> %u (marca=%lu)",
                  score_->value,
                  s.value,
                  (unsigned long)s.stamp);
      }

      // El callback actualiza la puntuación, la guarda en NVS
      // y solicita el repintado de la pantalla.
      if (events_.onRemoteScore) {
        events_.onRemoteScore(s.value, s.stamp);
      } else {
        // Respaldo por si no hay callback configurado.
        score_->value = s.value;
        score_->stamp = s.stamp;
      }

      score_->stampPending = false;
      break;
    }

    case FrameType::Config: {
      ConfigFrame c;
      if (!parseFrame(f.data, f.len, c)) {
        if (cfg::kDebugSerial) {
          ESP_LOGE(TAG, "CONFIG recibida con contenido no valido");
        }
        break;
      }

      tr_.sendAck(peer_, role_, h.seq);

      if (cfg::kDebugSerial) {
        ESP_LOGI(TAG, "Aplicando CONFIG: brillo=%u color=%u",
                 c.brightness, c.color);
      }

      if (events_.onConfig) events_.onConfig(c.brightness, c.color);
      break;
    }

    case FrameType::Test: {
      tr_.sendAck(peer_, role_, h.seq);

      // Una retransmisión (misma secuencia) no debe repetir el parpadeo.
      if (haveLastTest_ && lastTestSeq_ == h.seq) {
        if (cfg::kDebugSerial) {
          ESP_LOGW(TAG, "TEST duplicado (seq=%u): no se repite", h.seq);
        }
        break;
      }

      haveLastTest_ = true;
      lastTestSeq_ = h.seq;

      SimpleFrame t;
      initFrame(t, FrameType::TestAck, role_);

      const bool accepted = tr_.send(peer_, &t, sizeof(t));
      logSendResult(peer_, FrameType::TestAck, accepted);

      if (cfg::kDebugSerial) {
        ESP_LOGI(TAG, "Ejecutando prueba de LED");
      }

      if (events_.onTest) events_.onTest();
      break;
    }

    case FrameType::Unpair: {
      tr_.sendAck(peer_, role_, h.seq);

      if (cfg::kDebugSerial) {
        ESP_LOGW(TAG, "El controlador solicita desvincular el marcador");
      }

      // Retirar el destino un poco después, para que el ACK llegue a salir.
      memcpy(removeMac_, peer_, 6);
      removePending_ = true;
      removeAt_ = now + 300;
      paired_ = false;
      hasCtrlRx_ = false;
      wasLinkUp_ = false;
      clock_.reset();

      if (events_.onUnpaired) events_.onUnpaired();
      break;
    }

    default:
      if (cfg::kDebugSerial) {
        ESP_LOGW(TAG, "Tipo de trama no esperado: %u", h.type);
      }
      break;
  }
}

void ScoreboardLink::handlePairReq(const RxFrame& f, uint32_t now) {
  const bool fromSavedPeer = paired_ && macEqual(f.mac, peer_);

  // Se responde solo durante la ventana de emparejamiento o a mi controlador
  // ya emparejado (por si perdió mi PAIR_ACK anterior).
  if (!pairing_ && !fromSavedPeer) {
    if (cfg::kDebugSerial) {
      char address[18];
      formatMac(f.mac, address);
      ESP_LOGW(TAG, "PAIR_REQ ignorado fuera de ventana desde %s", address);
    }
    return;
  }

  if (!fromSavedPeer) {
    // Controlador nuevo: sustituye al anterior.
    if (paired_) {
      if (cfg::kDebugSerial) {
        char oldAddress[18];
        formatMac(peer_, oldAddress);
        ESP_LOGW(TAG, "Sustituyendo controlador anterior: %s", oldAddress);
      }

      tr_.removePeer(peer_);
    }

    memcpy(peer_, f.mac, 6);
    paired_ = true;

    if (!tr_.addPeer(peer_)) {
      if (cfg::kDebugSerial) {
        char address[18];
        formatMac(peer_, address);
        ESP_LOGE(TAG, "No se pudo registrar nuevo peer: %s", address);
      }
    }

    clock_.reset();
    hasCtrlRx_ = false;
    wasLinkUp_ = false;
    nextTimeReq_ = now;

    if (cfg::kDebugSerial) {
      char address[18];
      formatMac(peer_, address);
      ESP_LOGI(TAG, "Emparejamiento aceptado con %s", address);
    }

    if (events_.onPaired) events_.onPaired(peer_);
  } else if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "PAIR_REQ repetido del controlador ya emparejado");
  }

  pairing_ = false;

  SimpleFrame ack;
  initFrame(ack, FrameType::PairAck, role_);

  const bool accepted = tr_.send(f.mac, &ack, sizeof(ack));
  logSendResult(f.mac, FrameType::PairAck, accepted);
}

void ScoreboardLink::handleTimeResp(const RxFrame& f, uint32_t now) {
  TimeRespFrame r;
  if (!parseFrame(f.data, f.len, r)) {
    if (cfg::kDebugSerial) {
      ESP_LOGE(TAG, "TIME_RESP recibida con contenido no valido");
    }
    return;
  }

  const ClockSync::SampleResult res =
      clock_.addSample(r.t1, now, r.masterTime);

  if (res == ClockSync::SampleResult::ClockJump) {
    // El controlador se ha reiniciado: su tiempo común ha vuelto a 0. La marca
    // de la puntuación vigente pertenece a la "época" anterior; se pone a 0 (la
    // más antigua) para que los cambios nuevos del controlador prevalezcan.
    score_->stamp = 0;

    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "Salto de reloj detectado: controlador reiniciado");
    }
  }

  if (clock_.isSynced()) {
    nextTimeReq_ = now + timing::kClockSyncMs;

    if (cfg::kDebugSerial) {
      ESP_LOGI(TAG, "Reloj sincronizado con el controlador");
    }

    resolvePendingStamp(now);
  }
}

void ScoreboardLink::handleScore(const RxFrame& f, uint32_t now) {
  (void)now;

  ScoreFrame s;
  if (!parseFrame(f.data, f.len, s)) {
    if (cfg::kDebugSerial) {
      ESP_LOGE(TAG, "SCORE recibida con contenido no valido");
    }
    return;
  }

  tr_.sendAck(peer_, role_, s.h.seq);  // siempre se confirma, se adopte o no

  if (s.value > MAX_SCORE) {
    if (cfg::kDebugSerial) {
      ESP_LOGE(TAG, "SCORE descartada: valor fuera de rango (%u)", s.value);
    }
    return;
  }

  // Gana la marca más reciente. Con marcas iguales y valores distintos
  // prevalece el valor que ya tiene el marcador.
  if (static_cast<int32_t>(s.stamp - score_->stamp) > 0) {
    if (s.value != score_->value) {
      if (cfg::kDebugSerial) {
        ESP_LOGI(TAG, "Adoptando puntuacion remota: %u -> %u",
                 score_->value, s.value);
      }

      if (events_.onRemoteScore) {
        events_.onRemoteScore(s.value, s.stamp);
      }
    } else {
      score_->stamp = s.stamp;  // mismo valor: solo se actualiza la marca

      if (cfg::kDebugSerial) {
        ESP_LOGI(TAG, "Puntuacion igual: se actualiza marca a %lu",
                 (unsigned long)s.stamp);
      }
    }

    score_->stampPending = false;
  } else if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "SCORE remota no adoptada: marca=%lu vigente=%lu",
             (unsigned long)s.stamp,
             (unsigned long)score_->stamp);
  }
}

// ---------------------------------------------------------------------------
// Bucle
// ---------------------------------------------------------------------------

void ScoreboardLink::loop(uint32_t now) {
  if (!tr_.running()) return;

  tr_.loop(now);

  // Fin de la ventana de emparejamiento.
  if (pairing_ && static_cast<int32_t>(now - pairingUntil_) >= 0) {
    pairing_ = false;

    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "Ventana de emparejamiento caducada");
    }
  }

  // Retirada diferida del destino tras UNPAIR.
  if (removePending_ && static_cast<int32_t>(now - removeAt_) >= 0) {
    if (cfg::kDebugSerial) {
      char address[18];
      formatMac(removeMac_, address);
      ESP_LOGI(TAG, "Retirando peer tras UNPAIR: %s", address);
    }

    tr_.removePeer(removeMac_);
    removePending_ = false;
  }

  if (!paired_) return;

  // Al restablecerse el enlace se vuelve a medir el reloj de inmediato.
  const bool up = linkUp(now);

  if (up && !wasLinkUp_) {
    nextTimeReq_ = now;

    if (cfg::kDebugSerial) {
      ESP_LOGI(TAG, "Enlace con controlador recuperado");
    }
  } else if (!up && wasLinkUp_) {
    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "Enlace con controlador perdido");
    }
  }

  wasLinkUp_ = up;

  // Sincronización de reloj: cada 1 s mientras no hay sincronía, cada 30 s después.
  if (static_cast<int32_t>(now - nextTimeReq_) >= 0) {
    sendTimeReq(now);
    nextTimeReq_ = now +
        (clock_.isSynced()
             ? timing::kClockSyncMs
             : timing::kClockSyncRetryMs);
  }

  // HEARTBEAT a 1 Hz, solo con reloj sincronizado: la marca que lleva debe ser válida.
  if (clock_.isSynced() &&
      static_cast<int32_t>(now - nextHeartbeat_) >= 0) {
    sendHeartbeat();
    nextHeartbeat_ = now + timing::kHeartbeatMs;
  }
}
