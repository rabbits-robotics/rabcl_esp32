// テスト用。WAV のバイト列と、一時ファイルを作る
#ifndef TEST__WAV_BUILDER_HPP_
#define TEST__WAV_BUILDER_HPP_

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace wav_builder
{

using Bytes = std::vector<uint8_t>;

inline void PutU16(Bytes & out, uint16_t value)
{
  out.push_back(static_cast<uint8_t>(value & 0xFF));
  out.push_back(static_cast<uint8_t>(value >> 8));
}

inline void PutU32(Bytes & out, uint32_t value)
{
  PutU16(out, static_cast<uint16_t>(value & 0xFFFF));
  PutU16(out, static_cast<uint16_t>(value >> 16));
}

// チャンク。大きさの欄には size_field を書く（中身の長さと違う値も書ける）。詰め物は付けない
inline Bytes ChunkWithSize(const char * id, uint32_t size_field, const Bytes & body)
{
  Bytes out(id, id + 4);
  PutU32(out, size_field);
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

// チャンク。中身が奇数の長さなら、詰め物を 1 バイト付ける
inline Bytes Chunk(const char * id, const Bytes & body)
{
  Bytes out = ChunkWithSize(id, static_cast<uint32_t>(body.size()), body);
  if (body.size() % 2 != 0) {
    out.push_back(0);
  }
  return out;
}

// fmt チャンク。body_bytes が 16 より長ければ 0 で埋め、短ければ切る
inline Bytes Fmt(
  uint16_t format = 1, uint16_t channels = 1, uint32_t sample_rate = 48000, uint16_t bits = 16,
  size_t body_bytes = 16)
{
  Bytes body;
  PutU16(body, format);
  PutU16(body, channels);
  PutU32(body, sample_rate);
  PutU32(body, sample_rate * channels * bits / 8);
  PutU16(body, static_cast<uint16_t>(channels * bits / 8));
  PutU16(body, bits);
  body.resize(body_bytes, 0);
  return Chunk("fmt ", body);
}

inline Bytes SampleBytes(const std::vector<int16_t> & samples)
{
  Bytes body;
  for (const int16_t sample : samples) {
    PutU16(body, static_cast<uint16_t>(sample));
  }
  return body;
}

inline Bytes Data(const std::vector<int16_t> & samples)
{
  return Chunk("data", SampleBytes(samples));
}

inline Bytes Riff(std::initializer_list<Bytes> chunks, const char * form = "WAVE", const char * magic = "RIFF")
{
  Bytes body(form, form + 4);
  for (const Bytes & chunk : chunks) {
    body.insert(body.end(), chunk.begin(), chunk.end());
  }
  return ChunkWithSize(magic, static_cast<uint32_t>(body.size()), body);
}

// 48 kHz、16 ビット、モノラルの WAV
inline Bytes Wav(const std::vector<int16_t> & samples)
{
  return Riff({Fmt(), Data(samples)});
}

inline void WriteFile(const std::filesystem::path & path, const Bytes & bytes)
{
  std::filesystem::create_directories(path.parent_path());
  // 書けなかったら、テストを失敗にする（ファイルが無いせいで「鳴らさない」のテストが通ってしまうのを防ぐ）
  FILE * file = fopen(path.string().c_str(), "wb");
  if (file == nullptr) {
    throw std::runtime_error("cannot create " + path.string());
  }
  const size_t written = bytes.empty() ? 0 : fwrite(bytes.data(), 1, bytes.size(), file);
  if (fclose(file) != 0 || written != bytes.size()) {
    throw std::runtime_error("cannot write " + path.string());
  }
}

// 一時フォルダ。作って、消える時に中身ごと消す
class TempDir
{
public:
  // 同時に走るほかのテスト（別のプロセス）とぶつからないよう、名前に乱数を足す
  explicit TempDir(const std::string & name)
  : path_(std::filesystem::temp_directory_path() / (name + "_" + std::to_string(std::random_device()())))
  {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
    std::filesystem::create_directories(path_);
  }
  ~TempDir()
  {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }
  TempDir(const TempDir &) = delete;
  TempDir & operator=(const TempDir &) = delete;

  const std::filesystem::path & path() const {return path_;}

private:
  std::filesystem::path path_;
};

// バイト列を一時ファイルに書いて、読み込みで開く。消える時に閉じて消す
class TempFile
{
public:
  explicit TempFile(const Bytes & bytes)
  : dir_("rabcl_esp32_test_wav")
  {
    const std::filesystem::path path = dir_.path() / "file.wav";
    WriteFile(path, bytes);
    file_ = fopen(path.string().c_str(), "rb");
  }
  ~TempFile()
  {
    if (file_ != nullptr) {
      fclose(file_);
    }
  }
  TempFile(const TempFile &) = delete;
  TempFile & operator=(const TempFile &) = delete;

  FILE * get() const {return file_;}

private:
  TempDir dir_;
  FILE * file_ = nullptr;
};

}  // namespace wav_builder

#endif  // TEST__WAV_BUILDER_HPP_
