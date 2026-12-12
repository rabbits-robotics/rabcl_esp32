#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "rabcl_esp32/beep.hpp"

using rabcl_esp32::FillTone;
using rabcl_esp32::FillWarningBeep;
using rabcl_esp32::WarningBeepConfig;
using rabcl_esp32::WarningBeepPeriodSamples;

namespace
{

// 既定の設定（2000 Hz、150 ms / 500 ms、振幅 16000）での長さ [サンプル]
constexpr size_t ON_SAMPLES = 7200;
constexpr size_t PERIOD_SAMPLES = 24000;
constexpr size_t RAMP_SAMPLES = 240;
constexpr size_t CYCLE_SAMPLES = 24;  // 2000 Hz の 1 周

// 位置 0、位相 0 から count サンプル作る
std::vector<int16_t> Beep(size_t count, const WarningBeepConfig & config = WarningBeepConfig())
{
  std::vector<int16_t> out(count, 0x5555);
  uint32_t phase = 0;
  FillWarningBeep(out.data(), out.size(), 0, &phase, config);
  return out;
}

// begin から length サンプルの、絶対値の最大
int Peak(const std::vector<int16_t> & samples, size_t begin, size_t length)
{
  int peak = 0;
  for (size_t i = begin; i < begin + length; ++i) {
    peak = std::max(peak, std::abs(static_cast<int>(samples[i])));
  }
  return peak;
}

}  // namespace

TEST(Beep, PeriodSamples)
{
  WarningBeepConfig config;
  EXPECT_EQ(24000u, WarningBeepPeriodSamples(config));
  config.period_ms = 1;
  EXPECT_EQ(48u, WarningBeepPeriodSamples(config));
  config.period_ms = 0;
  EXPECT_EQ(1u, WarningBeepPeriodSamples(config));
}

TEST(Beep, FillToneHasTheRequestedFrequencyAndAmplitude)
{
  std::vector<int16_t> out(48000);
  uint32_t phase = 0;
  FillTone(out.data(), out.size(), 1000, 10000, &phase);

  int rising = 0;
  for (size_t i = 1; i < out.size(); ++i) {
    if (out[i - 1] < 0 && out[i] >= 0) {
      ++rising;
    }
  }
  EXPECT_NEAR(1000, rising, 1);
  const auto [min, max] = std::minmax_element(out.begin(), out.end());
  EXPECT_GE(*max, 9990);
  EXPECT_LE(*max, 10000);
  EXPECT_LE(*min, -9990);
  EXPECT_GE(*min, -10000);
}

TEST(Beep, FillToneContinuesThePhaseAcrossCalls)
{
  std::vector<int16_t> whole(200);
  uint32_t phase = 0;
  FillTone(whole.data(), whole.size(), 1000, 10000, &phase);

  std::vector<int16_t> parts(200);
  phase = 0;
  FillTone(parts.data(), 100, 1000, 10000, &phase);
  FillTone(parts.data() + 100, 100, 1000, 10000, &phase);
  EXPECT_EQ(whole, parts);
}

TEST(Beep, WarningBeepStartsAndEndsAtZero)
{
  const std::vector<int16_t> out = Beep(PERIOD_SAMPLES);
  EXPECT_EQ(0, out[0]);
  EXPECT_EQ(0, out[ON_SAMPLES - 1]);
}

TEST(Beep, WarningBeepRampsOver5Ms)
{
  const std::vector<int16_t> out = Beep(PERIOD_SAMPLES);
  // 鳴り始め: 1 周ごとの最大が、5 ms かけて上がっていく
  int previous = -1;
  for (size_t begin = 0; begin < RAMP_SAMPLES; begin += CYCLE_SAMPLES) {
    const int peak = Peak(out, begin, CYCLE_SAMPLES);
    EXPECT_GT(peak, previous) << "begin=" << begin;
    previous = peak;
  }
  EXPECT_LT(Peak(out, 0, CYCLE_SAMPLES), 2000);
  // 真ん中: どの 1 周も、ほぼ振幅いっぱい
  for (size_t begin = RAMP_SAMPLES; begin + CYCLE_SAMPLES <= ON_SAMPLES - RAMP_SAMPLES; begin += CYCLE_SAMPLES) {
    const int peak = Peak(out, begin, CYCLE_SAMPLES);
    EXPECT_GE(peak, 15900) << "begin=" << begin;
    EXPECT_LE(peak, 16000) << "begin=" << begin;
  }
  // 鳴り終わり: 1 周ごとの最大が下がっていく
  previous = 16001;
  for (size_t begin = ON_SAMPLES - RAMP_SAMPLES; begin < ON_SAMPLES; begin += CYCLE_SAMPLES) {
    const int peak = Peak(out, begin, CYCLE_SAMPLES);
    EXPECT_LT(peak, previous) << "begin=" << begin;
    previous = peak;
  }
}

TEST(Beep, WarningBeepIsSilentAfterOnMs)
{
  const std::vector<int16_t> out = Beep(PERIOD_SAMPLES);
  EXPECT_EQ(0, Peak(out, ON_SAMPLES, PERIOD_SAMPLES - ON_SAMPLES));
  EXPECT_GT(Peak(out, ON_SAMPLES - RAMP_SAMPLES, RAMP_SAMPLES), 0);
}

TEST(Beep, WarningBeepWrapsAtThePeriod)
{
  const std::vector<int16_t> head = Beep(100);

  std::vector<int16_t> out(110, 0x5555);
  uint32_t phase = 12345;  // 無音の区間で 0 に戻る
  FillWarningBeep(out.data(), out.size(), PERIOD_SAMPLES - 10, &phase, WarningBeepConfig());
  EXPECT_EQ(0, Peak(out, 0, 10));
  EXPECT_EQ(head, std::vector<int16_t>(out.begin() + 10, out.end()));
  EXPECT_GT(Peak(out, 10, 100), 0);
}

TEST(Beep, WarningBeepTakesThePositionModuloThePeriod)
{
  std::vector<int16_t> out(100, 0x5555);
  uint32_t phase = 0;
  FillWarningBeep(out.data(), out.size(), PERIOD_SAMPLES * 3, &phase, WarningBeepConfig());
  EXPECT_EQ(Beep(100), out);
}

TEST(Beep, WarningBeepInChunksEqualsOneShot)
{
  const std::vector<int16_t> whole = Beep(PERIOD_SAMPLES * 2);

  std::vector<int16_t> parts(PERIOD_SAMPLES * 2, 0x5555);
  uint32_t phase = 0;
  uint32_t position = 0;
  for (size_t begin = 0; begin < parts.size(); begin += 480) {
    FillWarningBeep(parts.data() + begin, 480, position, &phase, WarningBeepConfig());
    position = (position + 480) % PERIOD_SAMPLES;
  }
  EXPECT_EQ(whole, parts);
}

TEST(Beep, WarningBeepClampsOnMsToThePeriod)
{
  WarningBeepConfig config;
  config.on_ms = 800;
  const std::vector<int16_t> out = Beep(PERIOD_SAMPLES, config);
  EXPECT_EQ(0, out[0]);
  EXPECT_EQ(0, out[PERIOD_SAMPLES - 1]);
  for (size_t begin = RAMP_SAMPLES; begin + CYCLE_SAMPLES <= PERIOD_SAMPLES - RAMP_SAMPLES; begin += CYCLE_SAMPLES) {
    EXPECT_GE(Peak(out, begin, CYCLE_SAMPLES), 15900) << "begin=" << begin;
  }
}

TEST(Beep, WarningBeepWithZeroOnMsIsSilent)
{
  WarningBeepConfig config;
  config.on_ms = 0;
  EXPECT_EQ(0, Peak(Beep(PERIOD_SAMPLES, config), 0, PERIOD_SAMPLES));
}

TEST(Beep, WarningBeepShortensTheRampForAShortTone)
{
  // 2 ms = 96 サンプル。傾きは、鳴らす長さの半分（48 サンプル）までに縮む
  WarningBeepConfig config;
  config.on_ms = 2;
  const std::vector<int16_t> out = Beep(PERIOD_SAMPLES, config);
  EXPECT_EQ(0, out[0]);
  EXPECT_EQ(0, out[95]);
  EXPECT_GT(Peak(out, 24, 48), 10000);
  EXPECT_LE(Peak(out, 0, 96), 16000);
  EXPECT_EQ(0, Peak(out, 96, PERIOD_SAMPLES - 96));
}

TEST(Beep, WarningBeepUsesTheConfiguredAmplitude)
{
  WarningBeepConfig config;
  config.amplitude = 4000;
  const std::vector<int16_t> out = Beep(PERIOD_SAMPLES, config);
  const int peak = Peak(out, 0, PERIOD_SAMPLES);
  EXPECT_GE(peak, 3970);
  EXPECT_LE(peak, 4000);
}
