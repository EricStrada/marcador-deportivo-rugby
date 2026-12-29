
#include "ClockSync.h"

#include "protocol.h"

#include <stdint.h>
#include <stdlib.h>

namespace rugby {

void ClockSync::reset() {
  count_ = 0;
  next_ = 0;
  synced_ = false;
  offset_ = 0;
}

ClockSync::SampleResult ClockSync::addSample(uint32_t t1, uint32_t t2, uint32_t masterT) {
  // Ida y vuelta medida con el reloj local (módulo 2^32, seguro ante desbordamiento).
  const uint32_t rtt = t2 - t1;
  if (rtt > kMaxRttMs) return SampleResult::Rejected;

  // offset = T + rtt/2 - t2, calculado en uint32 y reinterpretado con signo.
  const int32_t offset = static_cast<int32_t>((masterT + rtt / 2) - t2);

  // ¿Salto del reloj maestro? Solo tiene sentido si ya estábamos sincronizados.
  SampleResult result = SampleResult::Accepted;
  if (synced_) {
    // Usar int64_t evita desbordamientos al restar offsets extremos.
    const int64_t delta = static_cast<int64_t>(offset) - static_cast<int64_t>(offset_);
    if (llabs(delta) > timing::kClockJumpMs) {
      count_ = 0;  // las mediciones antiguas pertenecen a otra "época" del controlador
      next_ = 0;
      result = SampleResult::ClockJump;
    }
  }

  // Guardar en el búfer circular.
  samples_[next_] = {rtt, offset};
  next_ = static_cast<uint8_t>((next_ + 1) % kWindow);
  if (count_ < kWindow) count_++;

  // Elegir la medición de menor RTT entre las almacenadas.
  uint8_t best = 0;
  for (uint8_t i = 1; i < count_; i++) {
    if (samples_[i].rtt < samples_[best].rtt) best = i;
  }
  offset_ = samples_[best].offset;
  synced_ = true;
  return result;
}

}  // namespace rugby
