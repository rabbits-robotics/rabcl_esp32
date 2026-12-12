#include "rabcl_esp32/beep.hpp"

#include <cmath>

namespace rabcl_esp32
{

namespace
{

constexpr float TWO_PI = 6.28318530718f;
constexpr float PHASE_TO_RAD = TWO_PI / 4294967296.0f;

uint32_t PhaseStep(uint32_t freq_hz)
{
  return static_cast<uint32_t>((static_cast<uint64_t>(freq_hz) << 32) / AUDIO_SAMPLE_RATE_HZ);
}

uint32_t MsToSamples(uint32_t ms)
{
  return static_cast<uint32_t>(static_cast<uint64_t>(ms) * AUDIO_SAMPLE_RATE_HZ / 1000);
}

}  // namespace

uint32_t WarningBeepPeriodSamples(const WarningBeepConfig & config)
{
  const uint32_t samples = MsToSamples(config.period_ms);
  return samples > 0 ? samples : 1;
}

void FillTone(int16_t * out, size_t count, uint32_t freq_hz, int16_t amplitude, uint32_t * phase)
{
  const uint32_t step = PhaseStep(freq_hz);
  for (size_t i = 0; i < count; ++i) {
    out[i] = static_cast<int16_t>(sinf(static_cast<float>(*phase) * PHASE_TO_RAD) * amplitude);
    *phase += step;
  }
}

void FillWarningBeep(
  int16_t * out, size_t count, uint32_t position, uint32_t * phase, const WarningBeepConfig & config)
{
  const uint32_t period = WarningBeepPeriodSamples(config);
  uint32_t on = MsToSamples(config.on_ms);
  if (on > period) {
    on = period;
  }
  uint32_t ramp = MsToSamples(BEEP_RAMP_MS);
  if (ramp > on / 2) {
    ramp = on / 2;
  }
  const uint32_t step = PhaseStep(config.freq_hz);
  uint32_t pos = position % period;
  for (size_t i = 0; i < count; ++i) {
    if (pos < on) {
      // 鳴らす区間の端からの距離で、音量を 0 から 1 まで上げ下げする
      const uint32_t from_edge = pos < on - 1 - pos ? pos : on - 1 - pos;
      const float gain = from_edge < ramp ? static_cast<float>(from_edge) / static_cast<float>(ramp) : 1.0f;
      out[i] = static_cast<int16_t>(sinf(static_cast<float>(*phase) * PHASE_TO_RAD) * config.amplitude * gain);
      *phase += step;
    } else {
      out[i] = 0;
      *phase = 0;  // 次の音は、いつも同じ位相から始める
    }
    ++pos;
    if (pos >= period) {
      pos = 0;
    }
  }
}

}  // namespace rabcl_esp32
