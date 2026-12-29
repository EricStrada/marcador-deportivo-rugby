
#include "EspNowTransport.h"

#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_netif.h>
#include <esp_event.h>
#include <esp_timer.h>
#include <esp_err.h>

#include <string.h>

namespace rugby {

EspNowTransport* EspNowTransport::instance_ = nullptr;

const uint8_t* EspNowTransport::broadcastMac() {
  static const uint8_t kBroadcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  return kBroadcast;
}

// ---------------------------------------------------------------------------
// Ciclo de vida de la radio
// ---------------------------------------------------------------------------

bool EspNowTransport::begin(uint8_t channel, bool longRange) {
  if (running_) return true;

  // Inicializar la interfaz de red.
  esp_err_t err = esp_netif_init();
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return false;

  // Crear el bucle de eventos predeterminado.
  err = esp_event_loop_create_default();
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return false;

  // Inicializar el controlador Wi-Fi.
  wifi_init_config_t wifiConfig = WIFI_INIT_CONFIG_DEFAULT();
  if (esp_wifi_init(&wifiConfig) != ESP_OK) return false;

  // No guardar la configuración Wi-Fi en flash.
  if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK) {
    esp_wifi_deinit();
    return false;
  }

  // Modo estación sin conectarse a ningún punto de acceso.
  if (esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) {
    esp_wifi_deinit();
    return false;
  }

  if (esp_wifi_start() != ESP_OK) {
    esp_wifi_deinit();
    return false;
  }

  // Potencia máxima de transmisión: 19,5 dBm.
  if (esp_wifi_set_max_tx_power(78) != ESP_OK) {
    esp_wifi_stop();
    esp_wifi_deinit();
    return false;
  }

  // Configurar los protocolos Wi-Fi permitidos.
  uint8_t protocol = WIFI_PROTOCOL_11B |
                     WIFI_PROTOCOL_11G |
                     WIFI_PROTOCOL_11N;

  if (longRange) {
    // Long Range: solo funciona si los dos extremos lo activan.
    protocol |= WIFI_PROTOCOL_LR;
  }

  if (esp_wifi_set_protocol(WIFI_IF_STA, protocol) != ESP_OK) {
    esp_wifi_stop();
    esp_wifi_deinit();
    return false;
  }

  // Canal fijo: sin conexión a un AP, el canal no lo cambia nadie más.
  if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) != ESP_OK) {
    esp_wifi_stop();
    esp_wifi_deinit();
    return false;
  }

  // Inicializar ESP-NOW.
  if (esp_now_init() != ESP_OK) {
    esp_wifi_stop();
    esp_wifi_deinit();
    return false;
  }

  instance_ = this;

  // Registrar el callback de recepción de ESP-IDF 4.4.5.
  if (esp_now_register_recv_cb(&EspNowTransport::onRecvStatic) != ESP_OK) {
    instance_ = nullptr;
    esp_now_deinit();
    esp_wifi_stop();
    esp_wifi_deinit();
    return false;
  }

  if (longRange) {
    // Configurar velocidad Long Range.
    if (esp_wifi_config_espnow_rate(WIFI_IF_STA, WIFI_PHY_RATE_LORA_250K) != ESP_OK) {
      instance_ = nullptr;
      esp_now_deinit();
      esp_wifi_stop();
      esp_wifi_deinit();
      return false;
    }
  }

  qHead_ = qTail_ = 0;
  memset(pending_, 0, sizeof(pending_));

  // Activar el transporte antes de registrar el destino de broadcast.
  running_ = true;

  // Destino de broadcast para el emparejamiento.
  if (!addPeer(broadcastMac())) {
    end();
    return false;
  }

  return true;
}

void EspNowTransport::end() {
  if (!running_) return;

  running_ = false;

  esp_now_deinit();
  instance_ = nullptr;

  // Apagar y liberar el controlador Wi-Fi.
  esp_wifi_stop();
  esp_wifi_deinit();

  memset(pending_, 0, sizeof(pending_));
  qHead_ = qTail_ = 0;
}

// ---------------------------------------------------------------------------
// Destinos
// ---------------------------------------------------------------------------

bool EspNowTransport::addPeer(const uint8_t* mac) {
  if (!running_ || mac == nullptr) return false;

  if (esp_now_is_peer_exist(mac)) return true;

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = 0;  // 0 = el canal actual
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;

  return esp_now_add_peer(&peer) == ESP_OK;
}

void EspNowTransport::removePeer(const uint8_t* mac) {
  if (mac == nullptr) return;

  // Cancelar lo que quedara pendiente hacia ese destino.
  for (auto& p : pending_) {
    if (p.used && macEqual(p.mac, mac)) p.used = false;
  }

  if (running_ && esp_now_is_peer_exist(mac)) {
    esp_now_del_peer(mac);
  }
}

// ---------------------------------------------------------------------------
// Recepción (contexto de la tarea Wi-Fi: solo encolar)
// ---------------------------------------------------------------------------

void EspNowTransport::onRecvStatic(const uint8_t* mac, const uint8_t* data, int len) {
  if (instance_ == nullptr || mac == nullptr || data == nullptr) return;

  // El callback antiguo de ESP-IDF 4.4.5 no proporciona el RSSI.
  const int8_t rssi = -127;

  instance_->enqueue(mac, rssi, data, len);
}

void EspNowTransport::enqueue(const uint8_t* mac, int8_t rssi, const uint8_t* data, int len) {
  if (mac == nullptr || data == nullptr) return;

  if (len < static_cast<int>(sizeof(FrameHeader)) ||
      len > static_cast<int>(kMaxFrameSize)) return;

  portENTER_CRITICAL(&mux_);

  const uint8_t next = static_cast<uint8_t>((qHead_ + 1) % kRxQueueSize);

  if (next != qTail_) {  // si la cola está llena se descarta la trama
    RxFrame& slot = queue_[qHead_];
    memcpy(slot.mac, mac, 6);
    slot.rssi = rssi;
    slot.len = static_cast<uint8_t>(len);
    memcpy(slot.data, data, len);
    qHead_ = next;
  }

  portEXIT_CRITICAL(&mux_);
}

bool EspNowTransport::dequeue(RxFrame& out) {
  bool got = false;

  portENTER_CRITICAL(&mux_);

  if (qTail_ != qHead_) {
    out = queue_[qTail_];
    qTail_ = static_cast<uint8_t>((qTail_ + 1) % kRxQueueSize);
    got = true;
  }

  portEXIT_CRITICAL(&mux_);

  return got;
}

// ---------------------------------------------------------------------------
// Envío
// ---------------------------------------------------------------------------

void EspNowTransport::rawSend(const uint8_t* mac, const uint8_t* data, size_t len) {
  // El resultado inmediato no es relevante: la fiabilidad la dan los ACK propios.
  esp_now_send(mac, data, len);
}

bool EspNowTransport::send(const uint8_t* mac, void* frame, size_t len) {
  if (!running_ || mac == nullptr || frame == nullptr ||
      len < sizeof(FrameHeader) || len > kMaxFrameSize) return false;

  FrameHeader* h = static_cast<FrameHeader*>(frame);
  h->version = PROTOCOL_VERSION;
  h->seq = nextSeq_++;

  if (!addPeer(mac)) return false;

  const FrameType type = static_cast<FrameType>(h->type);

  if (!isReliable(type)) {
    rawSend(mac, static_cast<const uint8_t*>(frame), len);
    return true;
  }

  // Trama fiable: buscar un hueco, reutilizando el del mismo tipo y destino.
  Pending* slot = nullptr;

  for (auto& p : pending_) {
    if (p.used && p.type == h->type && macEqual(p.mac, mac)) {
      slot = &p;  // sustituye a la anterior sin confirmar
      break;
    }
  }

  if (slot == nullptr) {
    for (auto& p : pending_) {
      if (!p.used) {
        slot = &p;
        break;
      }
    }
  }

  if (slot == nullptr) return false;  // tabla llena

  slot->used = true;
  memcpy(slot->mac, mac, 6);
  slot->type = h->type;
  slot->seq = h->seq;
  slot->len = static_cast<uint8_t>(len);
  memcpy(slot->data, frame, len);
  slot->retriesLeft = timing::kRetryCount;

  // Programar el primer reintento usando el reloj de ESP-IDF.
  const uint32_t now = static_cast<uint32_t>(esp_timer_get_time() / 1000);
  slot->nextAt = now + timing::kRetryIntervalMs;

  rawSend(mac, slot->data, len);

  return true;
}

void EspNowTransport::sendAck(const uint8_t* mac, uint8_t role, uint8_t ackedSeq) {
  AckFrame f;
  initFrame(f, FrameType::Ack, role);
  f.ackedSeq = ackedSeq;
  send(mac, &f, sizeof(f));
}

// ---------------------------------------------------------------------------
// Procesado periódico
// ---------------------------------------------------------------------------

void EspNowTransport::handleAck(const uint8_t* mac, uint8_t ackedSeq) {
  for (auto& p : pending_) {
    if (p.used && p.seq == ackedSeq && macEqual(p.mac, mac)) {
      p.used = false;

      uint8_t macCopy[6];  // copia local: el manejador puede reutilizar este hueco al enviar
      memcpy(macCopy, p.mac, 6);

      if (resultHandler_) {
        resultHandler_(macCopy, static_cast<FrameType>(p.type), true);
      }

      return;
    }
  }
}

void EspNowTransport::loop(uint32_t now) {
  if (!running_) return;

  // 1) Tramas recibidas.
  RxFrame f;

  while (dequeue(f)) {
    FrameHeader h;

    if (!parseFrame(f.data, f.len, h) || h.version != PROTOCOL_VERSION) continue;

    if (h.type == static_cast<uint8_t>(FrameType::Ack)) {
      AckFrame ack;

      if (parseFrame(f.data, f.len, ack)) {
        handleAck(f.mac, ack.ackedSeq);
      }
    }

    if (frameHandler_) frameHandler_(f);
  }

  // 2) Reintentos de las tramas fiables pendientes.
  for (auto& p : pending_) {
    if (!p.used || static_cast<int32_t>(now - p.nextAt) < 0) continue;

    if (p.retriesLeft == 0) {
      // Sin ACK tras el último reintento: envío fallido.
      p.used = false;

      uint8_t macCopy[6];
      memcpy(macCopy, p.mac, 6);

      if (resultHandler_) {
        resultHandler_(macCopy, static_cast<FrameType>(p.type), false);
      }
    } else {
      p.retriesLeft--;
      p.nextAt = now + timing::kRetryIntervalMs;
      rawSend(p.mac, p.data, p.len);
    }
  }
}

}  // namespace rugby
