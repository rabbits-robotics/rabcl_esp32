#include <gtest/gtest.h>

#include "fake_state.hpp"
#include "rabcl_esp32/pwm_out.hpp"

namespace rabcl_esp32
{

class PwmOutTest : public ::testing::Test
{
protected:
  void SetUp() override {fake_state::Reset();}

  // 50 Hz / 14 bit: 周期 20000 us を 16384 で刻む（1 LSB ≈ 1.22 us）
  static PwmOutConfig TestConfig(ledc_channel_t channel = LEDC_CHANNEL_0, gpio_num_t pin = GPIO_NUM_0)
  {
    PwmOutConfig cfg;
    cfg.pin = pin;
    cfg.timer = LEDC_TIMER_0;
    cfg.channel = channel;
    cfg.freq_hz = 50;
    cfg.resolution = LEDC_TIMER_14_BIT;
    cfg.initial_us = 1000;
    return cfg;
  }

  static fake_state::LedcChannelRecord & Channel(ledc_channel_t channel)
  {
    return fake_state::ledc_channels()[static_cast<int>(channel)];
  }
};

TEST_F(PwmOutTest, StartConfiguresTimerAndChannelWithInitialPulse)
{
  PwmOut out(TestConfig());
  ASSERT_EQ(ESP_OK, out.Start());

  const auto & timer = fake_state::ledc_timers()[LEDC_TIMER_0];
  EXPECT_EQ(LEDC_LOW_SPEED_MODE, timer.speed_mode);
  EXPECT_EQ(LEDC_TIMER_14_BIT, timer.duty_resolution);
  EXPECT_EQ(LEDC_TIMER_0, timer.timer_num);
  EXPECT_EQ(50u, timer.freq_hz);
  EXPECT_EQ(LEDC_AUTO_CLK, timer.clk_cfg);
  EXPECT_FALSE(timer.deconfigure);

  const auto & ch = Channel(LEDC_CHANNEL_0);
  EXPECT_EQ(0, ch.config.gpio_num);
  EXPECT_EQ(LEDC_LOW_SPEED_MODE, ch.config.speed_mode);
  EXPECT_EQ(LEDC_CHANNEL_0, ch.config.channel);
  EXPECT_EQ(LEDC_INTR_DISABLE, ch.config.intr_type);
  EXPECT_EQ(LEDC_TIMER_0, ch.config.timer_sel);
  EXPECT_EQ(819u, ch.config.duty);  // 1000 us → 1000 × 16384 / 20000 = 819.2
  EXPECT_EQ(0, ch.config.hpoint);
  EXPECT_EQ(0u, ch.config.flags.output_invert);
  EXPECT_EQ(1000u, out.pulse_us());
}

TEST_F(PwmOutTest, StartTwiceIsInvalidStateAndDoesNotReconfigure)
{
  PwmOut out(TestConfig());
  ASSERT_EQ(ESP_OK, out.Start());
  EXPECT_EQ(ESP_ERR_INVALID_STATE, out.Start());
  EXPECT_EQ(1, Channel(LEDC_CHANNEL_0).config_calls);
  EXPECT_EQ(1, fake_state::ledc_timer_config_calls());
}

TEST_F(PwmOutTest, SetPulseUsBeforeStartIsInvalidState)
{
  PwmOut out(TestConfig());
  EXPECT_EQ(ESP_ERR_INVALID_STATE, out.SetPulseUs(1200));
  EXPECT_TRUE(Channel(LEDC_CHANNEL_0).duties.empty());
}

TEST_F(PwmOutTest, SetPulseUsWritesRoundedDutyAndUpdates)
{
  PwmOut out(TestConfig());
  ASSERT_EQ(ESP_OK, out.Start());
  EXPECT_EQ(ESP_OK, out.SetPulseUs(1200));  // 983.04 → 983
  EXPECT_EQ(ESP_OK, out.SetPulseUs(1500));  // 1228.8 → 1229
  EXPECT_EQ(ESP_OK, out.SetPulseUs(2000));  // 1638.4 → 1638
  EXPECT_EQ(ESP_OK, out.SetPulseUs(0));
  EXPECT_EQ((std::vector<uint32_t>{983, 1229, 1638, 0}), Channel(LEDC_CHANNEL_0).duties);
  EXPECT_EQ(4, Channel(LEDC_CHANNEL_0).update_calls);
  EXPECT_EQ(0u, out.pulse_us());
}

TEST_F(PwmOutTest, SetPulseUsBeyondPeriodIsInvalidArg)
{
  PwmOut out(TestConfig());
  ASSERT_EQ(ESP_OK, out.Start());
  EXPECT_EQ(ESP_ERR_INVALID_ARG, out.SetPulseUs(20001));
  EXPECT_TRUE(Channel(LEDC_CHANNEL_0).duties.empty());
  EXPECT_EQ(1000u, out.pulse_us());
  EXPECT_EQ(ESP_OK, out.SetPulseUs(20000));  // 周期いっぱい = 2^14（ESP-IDF は [0, 2^res] を許す）
  EXPECT_EQ((std::vector<uint32_t>{16384}), Channel(LEDC_CHANNEL_0).duties);
}

TEST_F(PwmOutTest, DutyForMatchesResolutionAndFrequency)
{
  PwmOutConfig cfg = TestConfig();
  cfg.freq_hz = 400;                    // 周期 2500 us
  cfg.resolution = LEDC_TIMER_10_BIT;   // 1024
  PwmOut out(cfg);
  EXPECT_EQ(410u, out.DutyFor(1000));   // 409.6
  EXPECT_EQ(1024u, out.DutyFor(2500));
}

TEST_F(PwmOutTest, TwoOutputsShareTimerIndependently)
{
  PwmOut right(TestConfig(LEDC_CHANNEL_0, GPIO_NUM_0));
  PwmOut left(TestConfig(LEDC_CHANNEL_1, GPIO_NUM_1));
  ASSERT_EQ(ESP_OK, right.Start());
  ASSERT_EQ(ESP_OK, right.SetPulseUs(1200));
  ASSERT_EQ(ESP_OK, left.Start());  // 同じタイマーを再設定しても right の duty 履歴は変わらない
  EXPECT_EQ((std::vector<uint32_t>{983}), Channel(LEDC_CHANNEL_0).duties);
  EXPECT_EQ(1, Channel(LEDC_CHANNEL_1).config_calls);
  EXPECT_EQ(1, Channel(LEDC_CHANNEL_1).config.gpio_num);
  EXPECT_EQ(819u, Channel(LEDC_CHANNEL_1).config.duty);
  EXPECT_EQ(2, fake_state::ledc_timer_config_calls());
  ASSERT_EQ(ESP_OK, left.SetPulseUs(1500));
  EXPECT_EQ((std::vector<uint32_t>{983}), Channel(LEDC_CHANNEL_0).duties);
  EXPECT_EQ((std::vector<uint32_t>{1229}), Channel(LEDC_CHANNEL_1).duties);
}

}  // namespace rabcl_esp32
