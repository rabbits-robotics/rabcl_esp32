// WAV のヘッダの解釈。ハードウェアに触らない
#ifndef RABCL_ESP32__WAV_FILE_HPP_
#define RABCL_ESP32__WAV_FILE_HPP_

#include <cstdint>
#include <cstdio>

#include "rabcl_esp32/sound_format.hpp"

namespace rabcl_esp32
{

struct WavInfo
{
  uint16_t format;           // 1 = PCM
  uint16_t channels;
  uint32_t sample_rate;
  uint16_t bits_per_sample;
  uint32_t data_offset;      // PCM の先頭の位置 [バイト]
  uint32_t data_bytes;       // PCM の大きさ。ファイルの残りより大きければ、残りの大きさに直してある
};

// file の先頭からヘッダを読んで info を埋める。fmt と data のほかのチャンクは読み飛ばす。
// RIFF / WAVE でない、fmt か data が無い、fmt が短い、途中でファイルが終わる場合は false。
// 戻ったあとのファイルの位置は決まっていない。PCM を読む前に、data_offset へ移動する
bool ParseWavHeader(FILE * file, WavInfo * info);

// sound_format.hpp の形式（PCM）で、中身が 1 サンプル以上あるかどうか
bool IsPlayable(const WavInfo & info);

}  // namespace rabcl_esp32

#endif  // RABCL_ESP32__WAV_FILE_HPP_
