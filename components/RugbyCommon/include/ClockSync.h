/**
 * @file ClockSync.h
 * @brief Estimador del offset entre el reloj local y el tiempo común del controlador.
 *
 * Implementa la medición tipo NTP del apartado 4.5:
 *
 *   1. El marcador envía TIME_REQ con su tiempo local t1.
 *   2. El controlador responde con t1 y su tiempo común T.
 *   3. Al recibir la respuesta en t2, el marcador calcula
 *        offset = T + (t2 - t1) / 2 - t2
 *   4. Se queda con la medición de menor ida y vuelta de las últimas 5
 *      (la de menor RTT es la menos afectada por retardos de la radio).
 *
 * Después, tiempo_común = tiempo_local + offset (aritmética módulo 2^32).
 *
 * Si una medición nueva difiere del offset vigente en más de 1 s se concluye
 * que el controlador se ha reiniciado (su T vuelve a 0): se descartan las
 * mediciones antiguas y se avisa al llamante con SampleResult::ClockJump.
 */
#pragma once

#include <stdint.h>

namespace rugby {

class ClockSync {
 public:
  enum class SampleResult : uint8_t {
    Rejected,   ///< Medición descartada (ida y vuelta absurda).
    Accepted,   ///< Medición incorporada.
    ClockJump,  ///< Incorporada, pero el reloj maestro ha saltado (reinicio del controlador).
  };

  /// Olvida todas las mediciones: el reloj vuelve a estar "sin sincronizar".
  void reset();

  /// true cuando hay al menos una medición válida.
  bool isSynced() const { return synced_; }

  /**
   * Registra una medición.
   * @param t1        tiempo local al enviar TIME_REQ.
   * @param t2        tiempo local al recibir TIME_RESP.
   * @param masterT   tiempo común del controlador devuelto en TIME_RESP.
   */
  SampleResult addSample(uint32_t t1, uint32_t t2, uint32_t masterT);

  /// Convierte un tiempo local (millis) a tiempo común. Solo válido si isSynced().
  uint32_t toCommon(uint32_t localMs) const { return localMs + static_cast<uint32_t>(offset_); }

  /// Offset vigente (ms), para depuración.
  int32_t offset() const { return offset_; }

 private:
  static constexpr uint8_t kWindow = 5;           ///< Mediciones que se conservan.
  static constexpr uint32_t kMaxRttMs = 2000;     ///< Por encima, la medición no es fiable.

  struct Sample {
    uint32_t rtt;
    int32_t offset;
  };

  Sample samples_[kWindow] = {};
  uint8_t count_ = 0;   ///< Mediciones válidas almacenadas (≤ kWindow).
  uint8_t next_ = 0;    ///< Posición de la siguiente escritura (búfer circular).
  bool synced_ = false;
  int32_t offset_ = 0;
};

}  // namespace rugby
