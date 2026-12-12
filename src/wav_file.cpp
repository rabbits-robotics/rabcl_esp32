#include "rabcl_esp32/wav_file.hpp"

#include <cstring>

namespace rabcl_esp32
{

namespace
{

constexpr uint32_t FMT_MIN_BYTES = 16;
constexpr int MAX_CHUNKS = 64;  // 壊れたファイルで回り続けないための上限

uint16_t ReadU16(const uint8_t * p)
{
  return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t ReadU32(const uint8_t * p)
{
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
    (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

bool ParseWavHeader(FILE * file, WavInfo * info)
{
  if (file == nullptr || info == nullptr) {
    return false;
  }
  if (fseek(file, 0, SEEK_END) != 0) {
    return false;
  }
  const long end = ftell(file);
  if (end < 0 || fseek(file, 0, SEEK_SET) != 0) {
    return false;
  }
  const uint32_t file_size = static_cast<uint32_t>(end);

  uint8_t head[12];
  if (fread(head, 1, sizeof(head), file) != sizeof(head)) {
    return false;
  }
  if (memcmp(head, "RIFF", 4) != 0 || memcmp(head + 8, "WAVE", 4) != 0) {
    return false;
  }

  bool has_fmt = false;
  uint32_t pos = sizeof(head);
  for (int i = 0; i < MAX_CHUNKS; ++i) {
    uint8_t chunk[8];
    if (fread(chunk, 1, sizeof(chunk), file) != sizeof(chunk)) {
      return false;
    }
    pos += sizeof(chunk);
    const uint32_t size = ReadU32(chunk + 4);

    if (memcmp(chunk, "data", 4) == 0) {
      if (!has_fmt) {
        return false;
      }
      uint32_t bytes = size;
      if (bytes > file_size - pos) {
        bytes = file_size - pos;
      }
      info->data_offset = pos;
      info->data_bytes = bytes & ~1U;  // 16 ビットの端数は捨てる
      return true;
    }

    // チャンクの大きさが奇数のときは、詰め物が 1 バイト入る
    const uint64_t next = static_cast<uint64_t>(pos) + size + (size & 1U);
    if (next > file_size) {
      return false;
    }
    if (memcmp(chunk, "fmt ", 4) == 0) {
      uint8_t fmt[FMT_MIN_BYTES];
      if (size < FMT_MIN_BYTES || fread(fmt, 1, sizeof(fmt), file) != sizeof(fmt)) {
        return false;
      }
      info->format = ReadU16(fmt);
      info->channels = ReadU16(fmt + 2);
      info->sample_rate = ReadU32(fmt + 4);
      info->bits_per_sample = ReadU16(fmt + 14);
      has_fmt = true;
    }
    if (fseek(file, static_cast<long>(next), SEEK_SET) != 0) {
      return false;
    }
    pos = static_cast<uint32_t>(next);
  }
  return false;
}

bool IsPlayable(const WavInfo & info)
{
  return info.format == 1 && info.channels == AUDIO_CHANNELS && info.sample_rate == AUDIO_SAMPLE_RATE_HZ &&
    info.bits_per_sample == AUDIO_BITS_PER_SAMPLE && info.data_bytes >= sizeof(int16_t);
}

}  // namespace rabcl_esp32
