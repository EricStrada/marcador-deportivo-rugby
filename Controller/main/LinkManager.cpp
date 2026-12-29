
#include "LinkManager.h"

#include "config.h"

#include <esp_timer.h>
#include <esp_log.h>
#include <stdio.h>
#include <string.h>

using namespace rugby;

static const char* TAG = "LinkManager";

// ---------------------------------------------------------------------------
// Registro serie
// ---------------------------------------------------------------------------

static const char* frameTypeName(FrameType type) {
  switch (type) {
    case FrameType::PairReq:    return "PAIR_REQ";
    case FrameType::PairAck:    return "PAIR_ACK";
    case FrameType::Score:      return "SCORE";
    case FrameType::ScoreForce: return "SCORE_FORCE";
    case FrameType::Ack:        return "ACK";
    case FrameType::Heartbeat:  return "HEARTBEAT";
    case FrameType::TimeReq:    return "TIME_REQ";
    case FrameType::TimeResp:   return "TIME_RESP";
    case FrameType::Config:     return "CONFIG";
    case FrameType::Test:      return "TEST";
    case FrameType::TestAck:   return "TEST_ACK";
    case FrameType::Unpair:    return "UNPAIR";
    default:                   return "UNKNOWN";
  }
}

static void formatMac(const uint8_t* mac, char* out, size_t size) {
  snprintf(out, size, "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

// ---------------------------------------------------------------------------
// Tiempo
// ---------------------------------------------------------------------------

// Tiempo monotónico del controlador, expresado en milisegundos.
static uint32_t nowMs() {
  return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

// Compara marcas de tiempo teniendo en cuenta el desbordamiento de uint32_t.
static bool timestampAtLeast(uint32_t candidate, uint32_t reference) {
  return static_cast<int32_t>(candidate - reference) >= 0;
}

// ---------------------------------------------------------------------------
// Arranque
// ---------------------------------------------------------------------------

bool LinkManager::begin(Storage* storage,
                        uint8_t brightness0, uint8_t color0,
                        uint8_t brightness1, uint8_t color1,
                        bool connectedMode) {
  storage_ = storage;
  connectedMode_ = connectedMode;

  // En Auto, las puntuaciones empiezan en cero desde el arranque.
  // En Conn permanecen desconocidas hasta recibir el primer HEARTBEAT.
  if (!connectedMode_) {
    const uint32_t now = nowMs();

    for (uint8_t s = 0; s < 2; s++) {
      SideState& st = sides_[s];

      st.known = true;
      st.value = 0;
      st.stamp = now;
      st.sendPending = false;
      st.sendFailed = false;
      st.controllerAuthorityPending = false;
      st.mismatching = false;
    }

    if (cfg::kDebugSerial) {
      ESP_LOGI(TAG, "Arranque en modo AUTONOMO; puntuaciones inicializadas a cero");
    }
  }

  // Configuración individual de cada marcador.
  cfgBrightness_[0] = clampBrightnessLevel(brightness0);
  cfgColor_[0] = clampColor(color0);
  cfgBrightness_[1] = clampBrightnessLevel(brightness1);
  cfgColor_[1] = clampColor(color1);

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "Iniciando enlaces ESP-NOW");
    ESP_LOGI(TAG, "Configuracion COM1: brillo=%u, color=%u",
             cfgBrightness_[0], cfgColor_[0]);
    ESP_LOGI(TAG, "Configuracion COM2: brillo=%u, color=%u",
             cfgBrightness_[1], cfgColor_[1]);
    ESP_LOGI(TAG, "Canal=%u, longRange=%s",
             RADIO_CHANNEL,
             cfg::kUseLongRange ? "true" : "false");
  }

  // Registra los callbacks de recepción y resultado de transmisión.
  tr_.onFrame([this](const RxFrame& f) { handleFrame(f); });

  tr_.onResult([this](const uint8_t* mac, FrameType t, bool ok) {
    handleResult(mac, t, ok);
  });

  if (!tr_.begin(RADIO_CHANNEL, cfg::kUseLongRange)) {
    if (cfg::kDebugSerial) {
      ESP_LOGE(TAG, "No se pudo iniciar ESP-NOW");
    }
    return false;
  }

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "ESP-NOW iniciado correctamente");
  }

  // Recupera de NVS las MAC de los marcadores emparejados.
  for (uint8_t s = 0; s < 2; s++) {
    if (storage_->loadMac(s, sides_[s].mac)) {
      sides_[s].paired = true;
      tr_.addPeer(sides_[s].mac);

      if (cfg::kDebugSerial) {
        char macText[18];
        formatMac(sides_[s].mac, macText, sizeof(macText));
        ESP_LOGI(TAG, "COM%u: MAC recuperada de NVS: %s",
                 s + 1, macText);
      }
    } else if (cfg::kDebugSerial) {
      ESP_LOGI(TAG, "COM%u: sin MAC guardada", s + 1);
    }
  }

  return true;
}

// ---------------------------------------------------------------------------
// Consultas
// ---------------------------------------------------------------------------

bool LinkManager::linkUp(uint8_t s, uint32_t now) const {
  if (s > 1) return false;

  const SideState& st = sides_[s];
  return st.paired && st.hasRx &&
       static_cast<int32_t>(now - st.lastRx) < static_cast<int32_t>(timing::kLinkTimeoutMs);
}

char LinkManager::signalChar(uint8_t s, uint32_t now) const {
  if (s > 1) return '-';

  const SideState& st = sides_[s];

  if (!st.paired) return '-';
  if (!linkUp(s, now)) return '0';

  if (st.rssi >= -70) return '3';
  if (st.rssi >= -82) return '2';
  return '1';
}

bool LinkManager::inconsistent(uint8_t s, uint32_t now) const {
  if (s > 1) return true;

  // En modo autónomo no se exige sincronización con los marcadores.
  if (!connectedMode_) return false;

  const SideState& st = sides_[s];

  if (!st.paired || !linkUp(s, now)) return true;
  if (st.sendPending || st.sendFailed ||
      st.controllerAuthorityPending) return true;

  if (st.mismatching &&
      (now - st.mismatchSince) > timing::kInconsistentAfterMs) {
    return true;
  }

  return false;
}

int8_t LinkManager::findSideByMac(const uint8_t* mac) const {
  for (uint8_t s = 0; s < 2; s++) {
    if (sides_[s].paired && macEqual(sides_[s].mac, mac)) {
      return static_cast<int8_t>(s);
    }
  }
  return -1;
}

bool LinkManager::macInUse(const uint8_t* mac) const {
  return findSideByMac(mac) >= 0;
}

// ---------------------------------------------------------------------------
// Modo de funcionamiento y autoridad de puntuación
// ---------------------------------------------------------------------------

void LinkManager::setConnectedMode(bool connected, uint32_t now) {
  if (connectedMode_ == connected) return;

  connectedMode_ = connected;

  if (!connectedMode_) {
      // Al entrar en Auto, el controlador empieza con ambas puntuaciones a cero.
      for (uint8_t s = 0; s < 2; s++) {
          SideState& st = sides_[s];

          st.known = true;
          st.value = 0;
          st.stamp = now;

          st.sendPending = false;
          st.sendFailed = false;
          st.controllerAuthorityPending = false;
          st.mismatching = false;
      }

      if (cfg::kDebugSerial) {
          ESP_LOGI(TAG, "Modo AUTONOMO activado; puntuaciones reiniciadas a cero");
      }

      return;
  }

  if (cfg::kDebugSerial) {
      ESP_LOGI(TAG, "Modo CONECTADO activado; comprobando enlaces");
  }

  for (uint8_t s = 0; s < 2; s++) {
      SideState& st = sides_[s];

      if (linkUp(s, now)) {
          // Si hay conexión, el controlador impone su puntuación.
          imposeControllerScore(s, now);
      } else {
          // Sin conexión, la puntuación queda desconocida.
          st.known = false;
          st.sendPending = false;
          st.sendFailed = false;
          st.controllerAuthorityPending = false;
          st.mismatching = false;

          if (cfg::kDebugSerial) {
              ESP_LOGW(TAG, "COM%u: sin enlace al entrar en Conn; puntuacion desconocida", s + 1);
          }
      }
  }
}

void LinkManager::imposeControllerScore(uint8_t s, uint32_t now) {
  if (s > 1) return;

  SideState& st = sides_[s];

  st.known = true;
  st.stamp = now;
  st.sendPending = false;
  st.sendFailed = false;
  st.mismatching = false;

  if (!connectedMode_ || !st.paired) {
    st.controllerAuthorityPending = false;
    return;
  }

  // El controlador tiene autoridad sobre esta puntuación.
  // SCORE_FORCE permite imponerla aunque el marcador tenga un timestamp
  // posterior al del controlador.
  st.controllerAuthorityPending = true;

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG,
             "COM%u: imponiendo puntuacion del controlador: valor=%u, stamp=%lu",
             s + 1, st.value, static_cast<unsigned long>(st.stamp));
  }

  sendScore(s);
}

// ---------------------------------------------------------------------------
// Órdenes
// ---------------------------------------------------------------------------

void LinkManager::sendScore(uint8_t s) {
  if (s > 1 || !connectedMode_) return;

  SideState& st = sides_[s];
  if (!st.paired || !st.known) return;

  ScoreFrame f;

  // En modo conectado, la puntuación del controlador es la autoridad.
  // Se utiliza SCORE_FORCE para que el marcador no la descarte por timestamp.
  initFrame(f, FrameType::ScoreForce, static_cast<uint8_t>(s + 1));

  f.value = st.value;
  f.stamp = st.stamp;

  const bool queued = tr_.send(st.mac, &f, sizeof(f));

  st.sendPending = queued;

  if (!queued) {
    st.sendFailed = true;
  }

  if (cfg::kDebugSerial) {
    char macText[18];
    formatMac(st.mac, macText, sizeof(macText));

    ESP_LOGI(TAG,
             "TX SCORE_FORCE COM%u -> %s: valor=%u, stamp=%lu, queued=%s",
             s + 1, macText, st.value,
             static_cast<unsigned long>(st.stamp),
             queued ? "si" : "no");
  }
}

void LinkManager::changeScore(uint8_t s, uint8_t value, uint32_t now) {
  if (s > 1 || value > MAX_SCORE) return;

  SideState& st = sides_[s];

  st.known = true;
  st.value = value;
  st.stamp = now;
  st.mismatching = false;

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "Cambio de puntuacion COM%u: valor=%u, stamp=%lu",
             s + 1, value, static_cast<unsigned long>(now));
  }

  if (connectedMode_ && st.paired) {
    // El nuevo cambio del controlador también tiene autoridad.
    st.controllerAuthorityPending = true;
    sendScore(s);
  } else {
    st.sendPending = false;
    st.sendFailed = false;
    st.controllerAuthorityPending = false;
  }
}

void LinkManager::sendConfig(uint8_t s) {
  if (s > 1) return;

  SideState& st = sides_[s];
  if (!st.paired) return;

  ConfigFrame f;
  initFrame(f, FrameType::Config, static_cast<uint8_t>(s + 1));
  f.brightness = cfgBrightness_[s];
  f.color = cfgColor_[s];

  st.cfgPending = true;

  const bool queued = tr_.send(st.mac, &f, sizeof(f));

  if (cfg::kDebugSerial) {
    char macText[18];
    formatMac(st.mac, macText, sizeof(macText));
    ESP_LOGI(TAG,
             "TX CONFIG COM%u -> %s: brillo=%u, color=%u, queued=%s",
             s + 1, macText,
             cfgBrightness_[s], cfgColor_[s],
             queued ? "si" : "no");
  }
}

void LinkManager::pushConfig(uint8_t s,
                             uint8_t brightness,
                             uint8_t color) {
  if (s > 1) return;

  cfgBrightness_[s] = clampBrightnessLevel(brightness);
  cfgColor_[s] = clampColor(color);

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "Nueva configuracion COM%u: brillo=%u, color=%u",
             s + 1, cfgBrightness_[s], cfgColor_[s]);
  }

  sendConfig(s);
}

void LinkManager::startPairing(uint8_t s, uint32_t now) {
  if (s > 1) return;

  pairSide_ = static_cast<int8_t>(s);
  pairResult_ = AsyncResult::Pending;
  pairUntil_ = now + timing::kPairingWindowMs;
  nextPairReq_ = now;

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "Inicio de emparejamiento COM%u: ventana=%lu ms",
             s + 1,
             static_cast<unsigned long>(timing::kPairingWindowMs));
  }
}

void LinkManager::cancelPairing() {
  if (cfg::kDebugSerial && pairResult_ == AsyncResult::Pending) {
    ESP_LOGI(TAG, "Emparejamiento cancelado (COM%d)", pairSide_ + 1);
  }

  pairSide_ = -1;
  pairResult_ = AsyncResult::Idle;
}

void LinkManager::startTest(uint8_t s) {
  if (s > 1) return;

  testSide_ = static_cast<int8_t>(s);

  if (!sides_[s].paired) {
    testResult_ = AsyncResult::Err;

    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "TEST COM%u rechazado: no emparejado", s + 1);
    }
    return;
  }

  SimpleFrame f;
  initFrame(f, FrameType::Test, static_cast<uint8_t>(s + 1));

  const bool queued = tr_.send(sides_[s].mac, &f, sizeof(f));
  testResult_ = queued ? AsyncResult::Pending : AsyncResult::Err;

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "TX TEST COM%u: queued=%s",
             s + 1, queued ? "si" : "no");
  }
}

void LinkManager::clearPairing(uint8_t s) {
  SideState& st = sides_[s];

  st.paired = false;
  st.hasRx = false;
  st.wasUp = false;
  st.sendPending = false;
  st.sendFailed = false;
  st.hbValid = false;
  st.mismatching = false;
  st.cfgPending = false;
  st.controllerAuthorityPending = false;
  st.rssi = -127;
  memset(st.mac, 0, 6);

  storage_->clearMac(s);
}

void LinkManager::flushPendingRemove() {
  if (!removePending_) return;
  removePending_ = false;
  if (!macInUse(removeMac_)) tr_.removePeer(removeMac_);
}

void LinkManager::forget(uint8_t s, uint32_t now) {
  if (s > 1) return;

  SideState& st = sides_[s];
  if (!st.paired) return;

  uint8_t mac[6];
  memcpy(mac, st.mac, 6);

  if (cfg::kDebugSerial) {
    char macText[18];
    formatMac(mac, macText, sizeof(macText));
    ESP_LOGI(TAG, "Olvidando COM%u: MAC=%s, enlace=%s",
             s + 1, macText, linkUp(s, now) ? "activo" : "inactivo");
  }

  clearPairing(s);

  // Se envía siempre, aunque el enlace parezca caído: si el marcador está
  // apagado o averiado fallará tras los reintentos y no pasa nada.
  SimpleFrame f;
  initFrame(f, FrameType::Unpair, static_cast<uint8_t>(s + 1));

  const bool queued = tr_.send(mac, &f, sizeof(f));

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "TX UNPAIR COM%u: queued=%s", s + 1, queued ? "si" : "no");
  }

  // Si se encoló, handleResult(Unpair) retirará el peer al resolverse.
  if (!queued) tr_.removePeer(mac);
}

// ---------------------------------------------------------------------------
// Recepción
// ---------------------------------------------------------------------------

void LinkManager::handleFrame(const RxFrame& f) {
  const uint32_t now = nowMs();

  FrameHeader h;
  if (!parseFrame(f.data, f.len, h)) {
    if (cfg::kDebugSerial) {
      char macText[18];
      formatMac(f.mac, macText, sizeof(macText));
      ESP_LOGW(TAG, "RX trama invalida desde %s, len=%u",
               macText, f.len);
    }
    return;
  }

  const FrameType type = static_cast<FrameType>(h.type);

  if (cfg::kDebugSerial) {
    char macText[18];
    formatMac(f.mac, macText, sizeof(macText));
    ESP_LOGI(TAG, "RX %s desde %s: role=%u, seq=%u, len=%u, RSSI=%d",
             frameTypeName(type), macText, h.role, h.seq, f.len, f.rssi);
  }

  if (type == FrameType::PairAck) {
    handlePairAck(h, f, now);
    return;
  }

  if (h.role < 1 || h.role > 2) {
    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "RX %s ignorada: role invalido (%u)",
               frameTypeName(type), h.role);
    }
    return;
  }

  const uint8_t s = static_cast<uint8_t>(h.role - 1);
  SideState& st = sides_[s];

  if (!st.paired || !macEqual(f.mac, st.mac)) {
    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "RX %s ignorada en COM%u: MAC no emparejada",
               frameTypeName(type), s + 1);
    }
    return;
  }

  st.hasRx = true;
  st.lastRx = now;
  st.rssi = f.rssi;

  switch (type) {
    case FrameType::Heartbeat: {
      ScoreFrame hb;
      if (!parseFrame(f.data, f.len, hb)) {
        if (cfg::kDebugSerial) {
          ESP_LOGW(TAG, "HEARTBEAT COM%u invalido", s + 1);
        }
        break;
      }

      if (cfg::kDebugSerial) {
        ESP_LOGI(TAG, "HEARTBEAT COM%u: valor=%u, stamp=%lu",
                 s + 1, hb.value, static_cast<unsigned long>(hb.stamp));
      }

      onHeartbeat(s, hb.value, hb.stamp, now);
      tr_.sendAck(st.mac, h.role, h.seq);
      break;
    }

    case FrameType::Score: {
      ScoreFrame sc;
      if (!parseFrame(f.data, f.len, sc)) {
        if (cfg::kDebugSerial) {
          ESP_LOGW(TAG, "SCORE remoto COM%u invalido", s + 1);
        }
        break;
      }

      if (cfg::kDebugSerial) {
        ESP_LOGI(TAG, "SCORE remoto COM%u: valor=%u, stamp=%lu",
                 s + 1, sc.value, static_cast<unsigned long>(sc.stamp));
      }

      tr_.sendAck(st.mac, h.role, h.seq);
      onRemoteScore(s, sc.value, sc.stamp);
      break;
    }

    case FrameType::TimeReq: {
      TimeReqFrame req;
      if (!parseFrame(f.data, f.len, req)) {
        if (cfg::kDebugSerial) {
          ESP_LOGW(TAG, "TIME_REQ COM%u invalido", s + 1);
        }
        break;
      }

      TimeRespFrame resp;
      initFrame(resp, FrameType::TimeResp, h.role);
      resp.t1 = req.t1;
      resp.masterTime = nowMs();

      const bool queued = tr_.send(st.mac, &resp, sizeof(resp));

      if (cfg::kDebugSerial) {
        ESP_LOGI(TAG,
                 "TX TIME_RESP COM%u: t1=%lu, masterTime=%lu, queued=%s",
                 s + 1,
                 static_cast<unsigned long>(resp.t1),
                 static_cast<unsigned long>(resp.masterTime),
                 queued ? "si" : "no");
      }
      break;
    }

    case FrameType::TestAck:
      if (testResult_ == AsyncResult::Pending &&
          testSide_ == static_cast<int8_t>(s)) {
        testResult_ = AsyncResult::Ok;

        if (cfg::kDebugSerial) {
          ESP_LOGI(TAG, "TEST COM%u confirmado por el marcador", s + 1);
        }
      }
      break;
    
    case FrameType::Unpair: {
      if (cfg::kDebugSerial) {
        ESP_LOGW(TAG, "COM%u: el marcador solicita desemparejarse", s + 1);
      }

      tr_.sendAck(st.mac, h.role, h.seq);

      flushPendingRemove();               // por si había otra retirada en curso
      memcpy(removeMac_, st.mac, 6);
      removePending_ = true;
      removeAt_ = now + 300;

      clearPairing(s);                    // borra estado y MAC de NVS
      break;
    }

    default:
      break;
      
  }
}

void LinkManager::handlePairAck(const FrameHeader& h,
                                const RxFrame& f,
                                uint32_t now) {
  if (pairResult_ != AsyncResult::Pending || pairSide_ < 0) {
    if (cfg::kDebugSerial) {
      ESP_LOGD(TAG, "PAIR_ACK ignorado: no hay emparejamiento pendiente");
    }
    return;
  }

  if (h.role != static_cast<uint8_t>(pairSide_ + 1)) {
    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "PAIR_ACK ignorado: role=%u, esperado=%u",
               h.role, pairSide_ + 1);
    }
    return;
  }

  const uint8_t s = static_cast<uint8_t>(pairSide_);
  SideState& st = sides_[s];

  char macText[18];
  formatMac(f.mac, macText, sizeof(macText));

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "PAIR_ACK valido para COM%u desde %s",
             s + 1, macText);
  }

  if (st.paired && !macEqual(st.mac, f.mac)) {
    tr_.removePeer(st.mac);
  }

  memcpy(st.mac, f.mac, 6);
  st.paired = true;
  st.hasRx = true;
  st.lastRx = now;
  st.rssi = f.rssi;
  st.hbValid = false;
  st.sendFailed = false;

  tr_.addPeer(st.mac);
  storage_->saveMac(s, st.mac);

  pairResult_ = AsyncResult::Ok;
  pairSide_ = -1;

  if (cfg::kDebugSerial) {
    ESP_LOGI(TAG, "COM%u emparejado correctamente: %s; MAC guardada en NVS",
             s + 1, macText);
  }

  // Al emparejar, siempre se envía la configuración individual.
  sendConfig(s);

  // En Conn, si ya conocemos la puntuación, el controlador tiene autoridad.
  if (connectedMode_ && st.known) {
    imposeControllerScore(s, now);
  }
}

void LinkManager::onHeartbeat(uint8_t s,
                              uint8_t value,
                              uint32_t stamp,
                              uint32_t now) {
  SideState& st = sides_[s];

  if (value > MAX_SCORE) {
    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "HEARTBEAT COM%u rechazado: valor fuera de rango (%u)",
               s + 1, value);
    }
    return;
  }

  st.hbValid = true;
  st.hbValue = value;
  st.hbRxMs = now;

  // En Auto, los marcadores nunca modifican la puntuación del controlador.
  if (!connectedMode_) {
    if (cfg::kDebugSerial) {
      ESP_LOGD(TAG, "COM%u: HEARTBEAT recibido en modo Auto; puntuacion ignorada",
               s + 1);
    }
    return;
  }

  // Si el enlace acaba de recuperarse y el controlador ya conoce
  // la puntuación, el marcador no puede sustituirla con su HEARTBEAT.
  // Se impone primero el valor que conserva el controlador.
  if (!st.wasUp && st.known && !st.controllerAuthorityPending) {
    imposeControllerScore(s, now);
    return;
  }

  if (!st.known) {
    // Arranque en Conn: todavía no hay puntuación local conocida.
    // Se recupera inicialmente la puntuación del marcador.
    st.known = true;
    st.value = value;
    st.stamp = stamp;

    if (cfg::kDebugSerial) {
      ESP_LOGI(TAG, "COM%u: puntuacion inicial adoptada del marcador: %u",
               s + 1, value);
    }
    return;
  }

  if (st.controllerAuthorityPending) {
    if (value == st.value) {
      // El marcador ya confirma la puntuación impuesta por el controlador.
      st.controllerAuthorityPending = false;
      st.sendPending = false;
      st.sendFailed = false;
      st.mismatching = false;

      if (cfg::kDebugSerial) {
        ESP_LOGI(TAG, "COM%u: marcador sincronizado con el controlador (%u)",
                 s + 1, value);
      }
    } else {
      // No se compara el timestamp: la autoridad del controlador prevalece.
      if (cfg::kDebugSerial) {
        ESP_LOGW(TAG,
                 "COM%u: marcador aun muestra %u; controlador mantiene %u. Reenviando SCORE_FORCE",
                 s + 1, value, st.value);
      }

      sendScore(s);
    }
    return;
  }

  if (value != st.value) {
    if (st.sendPending) {
      if (cfg::kDebugSerial) {
        ESP_LOGD(TAG, "COM%u: HEARTBEAT distinto; esperando ACK de SCORE_FORCE",
                 s + 1);
      }
    } else if (timestampAtLeast(stamp, st.stamp)) {
      // Comportamiento de recuperación habitual cuando no hay imposición pendiente.
      if (cfg::kDebugSerial) {
        ESP_LOGW(TAG,
                 "COM%u: prevalece marcador (%u, stamp=%lu) sobre controlador (%u, stamp=%lu)",
                 s + 1, value, static_cast<unsigned long>(stamp),
                 st.value, static_cast<unsigned long>(st.stamp));
      }

      st.value = value;
      st.stamp = stamp;
    } else {
      if (cfg::kDebugSerial) {
        ESP_LOGW(TAG,
                 "COM%u: prevalece controlador (%u, stamp=%lu); reenviando SCORE_FORCE",
                 s + 1, st.value, static_cast<unsigned long>(st.stamp));
      }

      sendScore(s);
    }
  } else {
    st.stamp = stamp;
  }
}

void LinkManager::onRemoteScore(uint8_t s,
                                uint8_t value,
                                uint32_t stamp) {
  SideState& st = sides_[s];

  if (value > MAX_SCORE) {
    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "SCORE remoto COM%u rechazado: valor fuera de rango (%u)",
               s + 1, value);
    }
    return;
  }

  // En Auto, el marcador no tiene autoridad sobre la puntuación.
  if (!connectedMode_) {
    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "COM%u: SCORE remoto ignorado en modo Auto", s + 1);
    }
    return;
  }

  // Durante la imposición, tampoco puede sustituir el valor del controlador.
  if (st.controllerAuthorityPending) {
    if (cfg::kDebugSerial) {
      ESP_LOGW(TAG, "COM%u: SCORE remoto ignorado; autoridad del controlador pendiente",
               s + 1);
    }
    sendScore(s);
    return;
  }

  if (!st.known || timestampAtLeast(stamp, st.stamp)) {
    if (cfg::kDebugSerial) {
      ESP_LOGI(TAG, "COM%u: adoptando SCORE remoto: valor=%u, stamp=%lu",
               s + 1, value, static_cast<unsigned long>(stamp));
    }

    st.known = true;
    st.value = value;
    st.stamp = stamp;
    st.mismatching = false;
  } else if (cfg::kDebugSerial) {
    ESP_LOGW(TAG, "COM%u: SCORE remoto antiguo ignorado (valor=%u, stamp=%lu)",
             s + 1, value, static_cast<unsigned long>(stamp));
  }
}

void LinkManager::handleResult(const uint8_t* mac,
                               FrameType type,
                               bool delivered) {
  const int8_t s = findSideByMac(mac);

  if (cfg::kDebugSerial) {
    char macText[18];
    formatMac(mac, macText, sizeof(macText));
    ESP_LOGI(TAG, "Resultado TX %s para %s: %s",
             frameTypeName(type), macText,
             delivered ? "confirmado" : "sin confirmacion");
  }

  switch (type) {
    // SCORE_FORCE es la trama que envía el controlador para imponer
    // su puntuación. Se gestiona su confirmación igual que una trama SCORE.
    case FrameType::Score:
    case FrameType::ScoreForce:
      if (s >= 0) {
        sides_[s].sendPending = false;
        sides_[s].sendFailed = !delivered;

        // La confirmación de transporte no elimina la protección de autoridad.
        // Esta solo termina cuando un HEARTBEAT confirma el valor.

        if (cfg::kDebugSerial) {
          ESP_LOGI(TAG, "COM%d: %s %s",
                   s + 1, frameTypeName(type),
                   delivered ? "confirmado" : "fallido");
        }
      }
      break;

    case FrameType::Config:
      if (s >= 0) {
        sides_[s].cfgPending = !delivered;

        if (cfg::kDebugSerial) {
          ESP_LOGI(TAG, "COM%d: CONFIG %s",
                   s + 1, delivered ? "confirmada" : "pendiente de reenvio");
        }
      }
      break;

    case FrameType::Test:
      if (testResult_ == AsyncResult::Pending &&
          s >= 0 && s == testSide_) {
        testResult_ = delivered ? AsyncResult::Ok : AsyncResult::Err;

        if (cfg::kDebugSerial) {
          ESP_LOGI(TAG, "COM%d: resultado de TEST %s",
                   s + 1, delivered ? "correcto" : "fallido");
        }
      }
      break;

    case FrameType::Unpair:
      if (!macInUse(mac)) {
        tr_.removePeer(mac);

        if (cfg::kDebugSerial) {
          ESP_LOGI(TAG, "Destino UNPAIR retirado de ESP-NOW");
        }
      }
      break;

    default:
      break;
  }
}

// ---------------------------------------------------------------------------
// Bucle
// ---------------------------------------------------------------------------

void LinkManager::loop(uint32_t now) {
  tr_.loop(now);
  if (removePending_ && static_cast<int32_t>(now - removeAt_) >= 0) {
    flushPendingRemove();
  }

  // Emparejamiento: PAIR_REQ por broadcast cada 500 ms hasta agotar la ventana.
  if (pairResult_ == AsyncResult::Pending) {
    if (static_cast<int32_t>(now - pairUntil_) >= 0) {
      if (cfg::kDebugSerial) {
        ESP_LOGW(TAG, "Tiempo de emparejamiento agotado (COM%d)",
                 pairSide_ + 1);
      }

      pairResult_ = AsyncResult::Err;
      pairSide_ = -1;
    } else if (static_cast<int32_t>(now - nextPairReq_) >= 0) {
      SimpleFrame req;
      initFrame(req, FrameType::PairReq,
                static_cast<uint8_t>(pairSide_ + 1));

      const bool queued = tr_.send(EspNowTransport::broadcastMac(),
                                   &req, sizeof(req));

      if (cfg::kDebugSerial) {
        ESP_LOGI(TAG, "TX PAIR_REQ COM%d: queued=%s",
                 pairSide_ + 1, queued ? "si" : "no");
      }

      nextPairReq_ = now + timing::kPairReqPeriodMs;
    }
  }

  for (uint8_t s = 0; s < 2; s++) {
    SideState& st = sides_[s];
    const bool up = linkUp(s, now);

    if (up && !st.wasUp) {
      if (cfg::kDebugSerial) {
        ESP_LOGI(TAG, "COM%u: enlace activo (RSSI=%d dBm)",
                 s + 1, st.rssi);
      }

      if (st.cfgPending) {
        if (cfg::kDebugSerial) {
          ESP_LOGI(TAG, "COM%u: reenviando CONFIG pendiente", s + 1);
        }
        sendConfig(s);
      }

      // Al recuperar el enlace en Conn, el controlador vuelve a imponer
      // su puntuación si ya la conoce.
      if (connectedMode_ && st.known &&
          !st.controllerAuthorityPending) {
        imposeControllerScore(s, now);
    }
    }

    if (!up && st.wasUp) {
      if (cfg::kDebugSerial) {
        ESP_LOGW(TAG, "COM%u: enlace perdido", s + 1);
      }

      st.hbValid = false;
      st.mismatching = false;
    }

    st.wasUp = up;

    // En Auto no se comprueba la coherencia de las puntuaciones remotas.
    if (!connectedMode_) {
      st.mismatching = false;
      continue;
    }

    const bool mismatch = up && st.hbValid && st.known &&
                          st.hbValue != st.value;

    if (mismatch && !st.mismatching) {
      st.mismatching = true;
      st.mismatchSince = now;

      if (cfg::kDebugSerial) {
        ESP_LOGW(TAG, "COM%u: discrepancia HEARTBEAT=%u, controlador=%u",
                 s + 1, st.hbValue, st.value);
      }
    } else if (!mismatch) {
      st.mismatching = false;
    }

    if (st.sendFailed && up && !st.sendPending &&
        st.hbValid && st.hbValue == st.value) {
      st.sendFailed = false;

      if (cfg::kDebugSerial) {
        ESP_LOGI(TAG, "COM%u: puntuacion sincronizada de nuevo", s + 1);
      }
    }

    // Si la autoridad sigue pendiente y el enlace está activo, no dejamos
    // que un fallo de envío bloquee indefinidamente la sincronización.
    if (up && st.controllerAuthorityPending &&
        !st.sendPending && st.hbValid && st.hbValue != st.value) {
      sendScore(s);
    }
  }
}
