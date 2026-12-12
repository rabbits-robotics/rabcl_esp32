// ブザー音の波形の生成。ハードウェアに触らない
#ifndef RABCL_ESP32__BEEP_HPP_
#define RABCL_ESP32__BEEP_HPP_

#include <cstddef>
#include <cstdint>

#include "rabcl_esp32/sound_format.hpp"

namespace rabcl_esp32
{

// 鳴り始めと鳴り終わりの音量の傾き。プチッという音を避ける
constexpr uint32_t BEEP_RAMP_MS = 5;

// 警告のブザー音の形。on_ms だけ鳴らして、period_ms ごとに繰り返す
struct WarningBeepConfig
{
  uint32_t freq_hz = 2000;
  uint32_t on_ms = 150;
  uint32_t period_ms = 500;
  int16_t amplitude = 16000;
};

// 警告のブザー音の 1 周期のサンプル数
uint32_t WarningBeepPeriodSamples(const WarningBeepConfig & config);

// 正弦波を count サンプル作って out に書く。phase は 1 周を 2^32 とした位相で、呼び出しをまたいで続ける
void FillTone(int16_t * out, size_t count, uint32_t freq_hz, int16_t amplitude, uint32_t * phase);

// 警告のブザー音の、周期の中の位置 position（サンプル数）から count サンプルを作る。
// 鳴らす区間の両端に BEEP_RAMP_MS の傾きを付け、残りは無音にする。周期の終わりを越えたら、先頭に戻って続ける
void FillWarningBeep(
  int16_t * out, size_t count, uint32_t position, uint32_t * phase, const WarningBeepConfig & config);

}  // namespace rabcl_esp32

#endif  // RABCL_ESP32__BEEP_HPP_
