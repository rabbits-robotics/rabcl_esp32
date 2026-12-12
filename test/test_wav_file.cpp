#include <gtest/gtest.h>

#include <vector>

#include "rabcl_esp32/wav_file.hpp"
#include "wav_builder.hpp"

using rabcl_esp32::IsPlayable;
using rabcl_esp32::ParseWavHeader;
using rabcl_esp32::WavInfo;
using wav_builder::Bytes;
using wav_builder::Chunk;
using wav_builder::ChunkWithSize;
using wav_builder::Data;
using wav_builder::Fmt;
using wav_builder::Riff;
using wav_builder::SampleBytes;
using wav_builder::TempFile;
using wav_builder::Wav;

namespace
{

const std::vector<int16_t> HUNDRED_SAMPLES(100, 1234);

bool Parse(const Bytes & bytes, WavInfo * info)
{
  TempFile file(bytes);
  EXPECT_NE(nullptr, file.get());
  return ParseWavHeader(file.get(), info);
}

WavInfo PlayableInfo()
{
  WavInfo info = {};
  info.format = 1;
  info.channels = 1;
  info.sample_rate = 48000;
  info.bits_per_sample = 16;
  info.data_offset = 44;
  info.data_bytes = 200;
  return info;
}

}  // namespace

TEST(WavFile, ParsesAMinimalHeader)
{
  WavInfo info = {};
  ASSERT_TRUE(Parse(Wav(HUNDRED_SAMPLES), &info));
  EXPECT_EQ(1, info.format);
  EXPECT_EQ(1, info.channels);
  EXPECT_EQ(48000u, info.sample_rate);
  EXPECT_EQ(16, info.bits_per_sample);
  EXPECT_EQ(44u, info.data_offset);
  EXPECT_EQ(200u, info.data_bytes);
  EXPECT_TRUE(IsPlayable(info));
}

TEST(WavFile, ReadsTheFormatFields)
{
  WavInfo info = {};
  ASSERT_TRUE(Parse(Riff({Fmt(3, 2, 44100, 8), Data(HUNDRED_SAMPLES)}), &info));
  EXPECT_EQ(3, info.format);
  EXPECT_EQ(2, info.channels);
  EXPECT_EQ(44100u, info.sample_rate);
  EXPECT_EQ(8, info.bits_per_sample);
}

TEST(WavFile, SkipsUnknownChunks)
{
  WavInfo info = {};
  ASSERT_TRUE(Parse(Riff({Fmt(), Chunk("LIST", Bytes(10, 0xAA)), Data(HUNDRED_SAMPLES)}), &info));
  EXPECT_EQ(62u, info.data_offset);
  EXPECT_EQ(200u, info.data_bytes);
}

TEST(WavFile, SkipsAChunkBeforeFmt)
{
  WavInfo info = {};
  ASSERT_TRUE(Parse(Riff({Chunk("JUNK", Bytes(4, 0)), Fmt(), Data(HUNDRED_SAMPLES)}), &info));
  EXPECT_EQ(56u, info.data_offset);
  EXPECT_EQ(48000u, info.sample_rate);
}

TEST(WavFile, SkipsThePadByteOfAnOddSizedChunk)
{
  WavInfo info = {};
  ASSERT_TRUE(Parse(Riff({Fmt(), Chunk("LIST", Bytes(9, 0xAA)), Data(HUNDRED_SAMPLES)}), &info));
  EXPECT_EQ(62u, info.data_offset);
  EXPECT_EQ(200u, info.data_bytes);
}

TEST(WavFile, AcceptsALongerFmtChunk)
{
  WavInfo info = {};
  ASSERT_TRUE(Parse(Riff({Fmt(1, 1, 48000, 16, 18), Data(HUNDRED_SAMPLES)}), &info));
  EXPECT_EQ(46u, info.data_offset);
  EXPECT_EQ(16, info.bits_per_sample);
}

TEST(WavFile, RejectsDataBeforeFmt)
{
  WavInfo info = {};
  EXPECT_FALSE(Parse(Riff({Data(HUNDRED_SAMPLES), Fmt()}), &info));
}

TEST(WavFile, RejectsAShortFmtChunk)
{
  WavInfo info = {};
  EXPECT_FALSE(Parse(Riff({Fmt(1, 1, 48000, 16, 14), Data(HUNDRED_SAMPLES)}), &info));
}

TEST(WavFile, RejectsNonRiff)
{
  WavInfo info = {};
  EXPECT_FALSE(Parse(Riff({Fmt(), Data(HUNDRED_SAMPLES)}, "WAVE", "RIFX"), &info));
}

TEST(WavFile, RejectsNonWave)
{
  WavInfo info = {};
  EXPECT_FALSE(Parse(Riff({Fmt(), Data(HUNDRED_SAMPLES)}, "AVI "), &info));
}

TEST(WavFile, RejectsATruncatedHeader)
{
  const Bytes whole = Wav(HUNDRED_SAMPLES);
  WavInfo info = {};
  EXPECT_FALSE(Parse(Bytes(), &info));
  EXPECT_FALSE(Parse(Bytes(whole.begin(), whole.begin() + 11), &info));  // RIFF のヘッダの途中
  EXPECT_FALSE(Parse(Bytes(whole.begin(), whole.begin() + 16), &info));  // チャンクのヘッダの途中
  EXPECT_FALSE(Parse(Bytes(whole.begin(), whole.begin() + 20), &info));  // fmt の中身が無い
  EXPECT_FALSE(Parse(Bytes(whole.begin(), whole.begin() + 30), &info));  // fmt の中身の途中
  EXPECT_FALSE(Parse(Bytes(whole.begin(), whole.begin() + 40), &info));  // data のヘッダの途中
}

TEST(WavFile, RejectsAChunkLargerThanTheFile)
{
  WavInfo info = {};
  EXPECT_FALSE(Parse(Riff({Fmt(), ChunkWithSize("LIST", 1000, Bytes(10, 0)), Data(HUNDRED_SAMPLES)}), &info));
  EXPECT_FALSE(Parse(Riff({Fmt(), ChunkWithSize("LIST", 0xFFFFFFFFu, Bytes(10, 0))}), &info));
}

TEST(WavFile, RejectsAFileWithoutData)
{
  WavInfo info = {};
  EXPECT_FALSE(Parse(Riff({Fmt()}), &info));
}

TEST(WavFile, RejectsNullArguments)
{
  TempFile file(Wav(HUNDRED_SAMPLES));
  WavInfo info = {};
  EXPECT_FALSE(ParseWavHeader(nullptr, &info));
  EXPECT_FALSE(ParseWavHeader(file.get(), nullptr));
}

TEST(WavFile, FindsDataInThe64thChunk)
{
  Bytes body = {'W', 'A', 'V', 'E'};
  const auto append = [&body](const Bytes & chunk) {body.insert(body.end(), chunk.begin(), chunk.end());};
  for (int i = 0; i < 62; ++i) {
    append(Chunk("JUNK", Bytes()));
  }
  append(Fmt());
  append(Data(HUNDRED_SAMPLES));
  WavInfo info = {};
  EXPECT_TRUE(Parse(ChunkWithSize("RIFF", static_cast<uint32_t>(body.size()), body), &info));
  EXPECT_EQ(200u, info.data_bytes);
}

TEST(WavFile, StopsAfter64Chunks)
{
  Bytes body = {'W', 'A', 'V', 'E'};
  const auto append = [&body](const Bytes & chunk) {body.insert(body.end(), chunk.begin(), chunk.end());};
  for (int i = 0; i < 63; ++i) {
    append(Chunk("JUNK", Bytes()));
  }
  append(Fmt());
  append(Data(HUNDRED_SAMPLES));
  WavInfo info = {};
  EXPECT_FALSE(Parse(ChunkWithSize("RIFF", static_cast<uint32_t>(body.size()), body), &info));
}

TEST(WavFile, ClampsDataBytesToTheRestOfTheFile)
{
  WavInfo info = {};
  ASSERT_TRUE(Parse(Riff({Fmt(), ChunkWithSize("data", 1000, SampleBytes(HUNDRED_SAMPLES))}), &info));
  EXPECT_EQ(44u, info.data_offset);
  EXPECT_EQ(200u, info.data_bytes);
}

TEST(WavFile, DropsAnOddTrailingByte)
{
  Bytes body = SampleBytes(HUNDRED_SAMPLES);
  body.push_back(0x7F);
  WavInfo info = {};
  ASSERT_TRUE(Parse(Riff({Fmt(), ChunkWithSize("data", 201, body)}), &info));
  EXPECT_EQ(200u, info.data_bytes);
}

TEST(WavFile, AnEmptyDataChunkIsParsedButNotPlayable)
{
  WavInfo info = {};
  ASSERT_TRUE(Parse(Wav({}), &info));
  EXPECT_EQ(0u, info.data_bytes);
  EXPECT_FALSE(IsPlayable(info));
}

TEST(WavFile, IsPlayableChecksEveryField)
{
  EXPECT_TRUE(IsPlayable(PlayableInfo()));

  WavInfo info = PlayableInfo();
  info.format = 3;
  EXPECT_FALSE(IsPlayable(info));

  info = PlayableInfo();
  info.channels = 2;
  EXPECT_FALSE(IsPlayable(info));

  info = PlayableInfo();
  info.sample_rate = 44100;
  EXPECT_FALSE(IsPlayable(info));

  info = PlayableInfo();
  info.bits_per_sample = 8;
  EXPECT_FALSE(IsPlayable(info));

  info = PlayableInfo();
  info.data_bytes = 1;
  EXPECT_FALSE(IsPlayable(info));

  info = PlayableInfo();
  info.data_bytes = 2;
  EXPECT_TRUE(IsPlayable(info));
}
