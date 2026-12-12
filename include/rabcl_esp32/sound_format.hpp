// 鳴らす音の形式。1 つに固定する（48 kHz、16 ビット、モノラルの PCM）
#ifndef RABCL_ESP32__SOUND_FORMAT_HPP_
#define RABCL_ESP32__SOUND_FORMAT_HPP_

#include <cstdint>

namespace rabcl_esp32
{

constexpr uint32_t AUDIO_SAMPLE_RATE_HZ = 48000;
constexpr uint16_t AUDIO_BITS_PER_SAMPLE = 16;
constexpr uint16_t AUDIO_CHANNELS = 1;

}  // namespace rabcl_esp32

#endif  // RABCL_ESP32__SOUND_FORMAT_HPP_
