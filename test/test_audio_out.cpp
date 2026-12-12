#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "fake_state.hpp"
#include "rabcl_esp32/audio_out.hpp"

using rabcl_esp32::AudioOut;
using rabcl_esp32::AudioOutConfig;

namespace
{

constexpr uint8_t CODEC_ADDR = 0x18;

class AudioOutTest : public ::testing::Test
{
protected:
  void SetUp() override {fake_state::Reset();}
  void TearDown() override {fake_state::Reset();}

  AudioOutConfig MakeConfig()
  {
    AudioOutConfig config;
    config.i2c_bus = &bus_;
    config.i2c_addr = CODEC_ADDR;
    config.i2s_port = I2S_NUM_1;
    config.mclk = GPIO_NUM_30;
    config.bclk = GPIO_NUM_31;
    config.ws = GPIO_NUM_32;
    config.dout = GPIO_NUM_33;
    config.volume_percent = 35;
    return config;
  }

  // 初期化の途中で失敗したあと、作ったものが全部 1 回ずつ消されていること
  void ExpectEverythingReleased()
  {
    const auto & codec = fake_state::codec();
    for (const fake_state::Created * record :
      {&codec.data_if, &codec.ctrl_if, &codec.gpio_if, &codec.codec_if, &codec.dev})
    {
      EXPECT_EQ(record->created, record->deleted);
      EXPECT_EQ(0, record->bad_deletes);
    }
    EXPECT_EQ(0, fake_state::i2s().alive);
    EXPECT_EQ(0, fake_state::i2s().bad_deletes);
    EXPECT_EQ(fake_state::i2s().new_result == ESP_OK ? 1 : 0, fake_state::i2s().del_calls);
  }

  i2c_master_bus_t bus_ = {};
};

}  // namespace

TEST_F(AudioOutTest, ConstructorDoesNotTouchHardware)
{
  AudioOut audio(MakeConfig());
  EXPECT_FALSE(audio.ok());
  EXPECT_EQ(0, fake_state::i2c_probe().calls);
  EXPECT_EQ(0, fake_state::i2s().new_calls);
}

TEST_F(AudioOutTest, StartRequiresAnI2cBus)
{
  AudioOutConfig config = MakeConfig();
  config.i2c_bus = nullptr;
  AudioOut audio(config);
  EXPECT_EQ(ESP_ERR_INVALID_ARG, audio.Start());
  EXPECT_FALSE(audio.ok());
  EXPECT_EQ(0, fake_state::i2c_probe().calls);
  EXPECT_EQ(0, fake_state::i2s().new_calls);
}

TEST_F(AudioOutTest, StartWaitsUntilTheCodecAnswers)
{
  fake_state::i2c_probe().results = {ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_OK};
  AudioOut audio(MakeConfig());
  EXPECT_EQ(ESP_OK, audio.Start());
  EXPECT_TRUE(audio.ok());
  EXPECT_EQ(4, fake_state::i2c_probe().calls);
  EXPECT_EQ(std::vector<TickType_t>(3, pdMS_TO_TICKS(10)), fake_state::delays());
  EXPECT_EQ(&bus_, fake_state::i2c_probe().last_bus);
  EXPECT_EQ(CODEC_ADDR, fake_state::i2c_probe().last_addr);
  EXPECT_EQ(20, fake_state::i2c_probe().last_timeout_ms);
}

TEST_F(AudioOutTest, StartGivesUpAfterOneSecond)
{
  fake_state::i2c_probe().fallback = ESP_ERR_TIMEOUT;
  AudioOut audio(MakeConfig());
  EXPECT_EQ(ESP_ERR_NOT_FOUND, audio.Start());
  EXPECT_FALSE(audio.ok());
  EXPECT_GE(fake_state::now_us(), 1000000);
  EXPECT_LE(fake_state::now_us(), 1010000);
  EXPECT_EQ(0, fake_state::i2s().new_calls);
}

TEST_F(AudioOutTest, StartConfiguresI2s)
{
  AudioOut audio(MakeConfig());
  ASSERT_EQ(ESP_OK, audio.Start());

  const auto & i2s = fake_state::i2s();
  EXPECT_EQ(1, i2s.new_calls);
  EXPECT_EQ(I2S_NUM_1, i2s.chan_config.id);
  EXPECT_EQ(I2S_ROLE_MASTER, i2s.chan_config.role);
  EXPECT_EQ(4u, i2s.chan_config.dma_desc_num);
  EXPECT_EQ(256u, i2s.chan_config.dma_frame_num);
  EXPECT_TRUE(i2s.chan_config.auto_clear);
  EXPECT_FALSE(i2s.rx_requested);

  EXPECT_EQ(1, i2s.init_calls);
  EXPECT_EQ(48000u, i2s.std_config.clk_cfg.sample_rate_hz);
  EXPECT_EQ(I2S_DATA_BIT_WIDTH_16BIT, i2s.std_config.slot_cfg.data_bit_width);
  EXPECT_EQ(I2S_SLOT_MODE_MONO, i2s.std_config.slot_cfg.slot_mode);
  EXPECT_EQ(GPIO_NUM_30, i2s.std_config.gpio_cfg.mclk);
  EXPECT_EQ(GPIO_NUM_31, i2s.std_config.gpio_cfg.bclk);
  EXPECT_EQ(GPIO_NUM_32, i2s.std_config.gpio_cfg.ws);
  EXPECT_EQ(GPIO_NUM_33, i2s.std_config.gpio_cfg.dout);
  EXPECT_EQ(GPIO_NUM_NC, i2s.std_config.gpio_cfg.din);

  EXPECT_EQ(1, i2s.enable_calls);
  EXPECT_EQ(0, i2s.del_calls);
}

TEST_F(AudioOutTest, StartConfiguresTheCodec)
{
  AudioOut audio(MakeConfig());
  ASSERT_EQ(ESP_OK, audio.Start());

  const auto & codec = fake_state::codec();
  EXPECT_EQ(1, codec.i2s_cfg.port);
  EXPECT_EQ(static_cast<void *>(fake_state::i2s().last_tx), codec.i2s_cfg.tx_handle);
  EXPECT_EQ(nullptr, codec.i2s_cfg.rx_handle);
  EXPECT_EQ(0x30, codec.i2c_cfg.addr);  // 7 ビットの 0x18 を、1 ビットずらした形
  EXPECT_EQ(static_cast<void *>(&bus_), codec.i2c_cfg.bus_handle);

  EXPECT_NE(nullptr, codec.es8311_cfg.ctrl_if);
  EXPECT_NE(nullptr, codec.es8311_cfg.gpio_if);
  EXPECT_EQ(ESP_CODEC_DEV_WORK_MODE_DAC, codec.es8311_cfg.codec_mode);
  EXPECT_EQ(-1, codec.es8311_cfg.pa_pin);  // アンプのピンは、コーデックに任せない
  EXPECT_FALSE(codec.es8311_cfg.pa_reverted);
  EXPECT_FALSE(codec.es8311_cfg.master_mode);
  EXPECT_TRUE(codec.es8311_cfg.use_mclk);

  EXPECT_EQ(ESP_CODEC_DEV_TYPE_OUT, codec.dev_cfg.dev_type);
  EXPECT_NE(nullptr, codec.dev_cfg.codec_if);
  EXPECT_NE(nullptr, codec.dev_cfg.data_if);

  EXPECT_EQ(1, codec.open_calls);
  EXPECT_EQ(16, codec.sample_info.bits_per_sample);
  EXPECT_EQ(1, codec.sample_info.channel);
  EXPECT_EQ(48000u, codec.sample_info.sample_rate);
  EXPECT_EQ(0, codec.close_calls);
}

TEST_F(AudioOutTest, StartAppliesTheInitialVolume)
{
  AudioOut audio(MakeConfig());
  ASSERT_EQ(ESP_OK, audio.Start());
  EXPECT_EQ(std::vector<int>{35}, fake_state::codec().volumes);
}

TEST_F(AudioOutTest, StartFailureAtNewChannelReleasesEverythingOnce)
{
  fake_state::i2s().new_result = ESP_ERR_NO_MEM;
  AudioOut audio(MakeConfig());
  EXPECT_EQ(ESP_ERR_NO_MEM, audio.Start());
  EXPECT_FALSE(audio.ok());
  EXPECT_EQ(0, fake_state::i2s().init_calls);
  ExpectEverythingReleased();
}

TEST_F(AudioOutTest, StartFailureAtInitStdModeReleasesEverythingOnce)
{
  fake_state::i2s().init_result = ESP_ERR_INVALID_ARG;
  AudioOut audio(MakeConfig());
  EXPECT_EQ(ESP_ERR_INVALID_ARG, audio.Start());
  EXPECT_FALSE(audio.ok());
  EXPECT_EQ(0, fake_state::i2s().enable_calls);
  ExpectEverythingReleased();
}

TEST_F(AudioOutTest, StartFailureAtEnableReleasesEverythingOnce)
{
  fake_state::i2s().enable_result = ESP_ERR_INVALID_STATE;
  AudioOut audio(MakeConfig());
  EXPECT_EQ(ESP_ERR_INVALID_STATE, audio.Start());
  EXPECT_FALSE(audio.ok());
  EXPECT_EQ(0, fake_state::codec().data_if.created);
  ExpectEverythingReleased();
}

TEST_F(AudioOutTest, StartFailureAtDataIfReleasesEverythingOnce)
{
  fake_state::codec().data_if.fail = true;
  AudioOut audio(MakeConfig());
  EXPECT_EQ(ESP_FAIL, audio.Start());
  EXPECT_FALSE(audio.ok());
  EXPECT_EQ(0, fake_state::codec().codec_if.created);
  ExpectEverythingReleased();
}

TEST_F(AudioOutTest, StartFailureAtCtrlIfReleasesEverythingOnce)
{
  fake_state::codec().ctrl_if.fail = true;
  AudioOut audio(MakeConfig());
  EXPECT_EQ(ESP_FAIL, audio.Start());
  EXPECT_FALSE(audio.ok());
  EXPECT_EQ(0, fake_state::codec().codec_if.created);
  ExpectEverythingReleased();
}

TEST_F(AudioOutTest, StartFailureAtGpioIfReleasesEverythingOnce)
{
  fake_state::codec().gpio_if.fail = true;
  AudioOut audio(MakeConfig());
  EXPECT_EQ(ESP_FAIL, audio.Start());
  EXPECT_FALSE(audio.ok());
  EXPECT_EQ(0, fake_state::codec().codec_if.created);
  ExpectEverythingReleased();
}

TEST_F(AudioOutTest, StartFailureAtCodecIfReleasesEverythingOnce)
{
  fake_state::codec().codec_if.fail = true;
  AudioOut audio(MakeConfig());
  EXPECT_EQ(ESP_FAIL, audio.Start());
  EXPECT_FALSE(audio.ok());
  EXPECT_EQ(0, fake_state::codec().dev.created);
  ExpectEverythingReleased();
}

TEST_F(AudioOutTest, StartFailureAtDevNewReleasesEverythingOnce)
{
  fake_state::codec().dev.fail = true;
  AudioOut audio(MakeConfig());
  EXPECT_EQ(ESP_FAIL, audio.Start());
  EXPECT_FALSE(audio.ok());
  EXPECT_EQ(0, fake_state::codec().open_calls);
  ExpectEverythingReleased();
}

TEST_F(AudioOutTest, StartFailureAtDevOpenReleasesEverythingOnce)
{
  fake_state::codec().open_result = ESP_CODEC_DEV_DRV_ERR;
  AudioOut audio(MakeConfig());
  EXPECT_EQ(ESP_FAIL, audio.Start());
  EXPECT_FALSE(audio.ok());
  EXPECT_TRUE(fake_state::codec().volumes.empty());
  EXPECT_EQ(1, fake_state::codec().dev.deleted);
  ExpectEverythingReleased();
}

// 消す順番: デバイス → コーデックの口 → 制御と GPIO の口 → データの口 → I2S のチャネル。
// 本物では、コーデックの口を消すときに、制御と GPIO の口を使う。チャネルは、止めてからでないと消せない
TEST_F(AudioOutTest, StartFailureReleasesInDependencyOrder)
{
  fake_state::codec().open_result = ESP_CODEC_DEV_DRV_ERR;
  AudioOut audio(MakeConfig());
  ASSERT_EQ(ESP_FAIL, audio.Start());

  const auto & events = fake_state::events();
  const auto open = std::find(events.begin(), events.end(), "esp_codec_dev_open");
  ASSERT_NE(events.end(), open);
  EXPECT_EQ(
    (std::vector<std::string>{"esp_codec_dev_close", "esp_codec_dev_delete", "audio_codec_delete_codec_if",
      "audio_codec_delete_ctrl_if", "audio_codec_delete_gpio_if", "audio_codec_delete_data_if",
      "i2s_channel_disable", "i2s_del_channel"}),
    std::vector<std::string>(open + 1, events.end()));
}

TEST_F(AudioOutTest, SecondStartIsRejected)
{
  AudioOut audio(MakeConfig());
  ASSERT_EQ(ESP_OK, audio.Start());
  EXPECT_EQ(ESP_ERR_INVALID_STATE, audio.Start());
  EXPECT_TRUE(audio.ok());
  EXPECT_EQ(1, fake_state::i2s().new_calls);
  EXPECT_EQ(1, fake_state::codec().dev.created);
}

TEST_F(AudioOutTest, StartCanBeRetriedAfterAFailure)
{
  AudioOut audio(MakeConfig());
  fake_state::codec().codec_if.fail = true;
  ASSERT_EQ(ESP_FAIL, audio.Start());
  fake_state::codec().codec_if.fail = false;
  EXPECT_EQ(ESP_OK, audio.Start());
  EXPECT_TRUE(audio.ok());
  EXPECT_EQ(1, fake_state::i2s().alive);
}

TEST_F(AudioOutTest, WriteBeforeStartIsRejected)
{
  AudioOut audio(MakeConfig());
  const int16_t samples[2] = {1, 2};
  EXPECT_EQ(ESP_ERR_INVALID_STATE, audio.Write(samples, 2));
  EXPECT_EQ(0u, fake_state::codec().write_calls);
}

TEST_F(AudioOutTest, SetVolumeBeforeStartIsRejected)
{
  AudioOut audio(MakeConfig());
  EXPECT_EQ(ESP_ERR_INVALID_STATE, audio.SetVolume(50));
  EXPECT_TRUE(fake_state::codec().volumes.empty());
}

TEST_F(AudioOutTest, WritePassesSamplesToTheCodec)
{
  AudioOut audio(MakeConfig());
  ASSERT_EQ(ESP_OK, audio.Start());
  const int16_t samples[3] = {100, -200, 32767};
  EXPECT_EQ(ESP_OK, audio.Write(samples, 3));
  EXPECT_EQ((std::vector<int16_t>{100, -200, 32767}), fake_state::codec().written);
  EXPECT_EQ(std::vector<size_t>{3}, fake_state::codec().write_sizes);
}

TEST_F(AudioOutTest, WriteOfZeroSamplesDoesNothing)
{
  AudioOut audio(MakeConfig());
  ASSERT_EQ(ESP_OK, audio.Start());
  const int16_t samples[1] = {1};
  EXPECT_EQ(ESP_OK, audio.Write(samples, 0));
  EXPECT_EQ(0u, fake_state::codec().write_calls);
}

TEST_F(AudioOutTest, WriteReportsFailure)
{
  AudioOut audio(MakeConfig());
  ASSERT_EQ(ESP_OK, audio.Start());
  fake_state::codec().write_fails = [](size_t) {return true;};
  const int16_t samples[2] = {1, 2};
  EXPECT_EQ(ESP_FAIL, audio.Write(samples, 2));
  EXPECT_TRUE(fake_state::codec().written.empty());
}

TEST_F(AudioOutTest, SetVolumeClampsToZeroToHundred)
{
  AudioOut audio(MakeConfig());
  ASSERT_EQ(ESP_OK, audio.Start());
  EXPECT_EQ(ESP_OK, audio.SetVolume(-5));
  EXPECT_EQ(ESP_OK, audio.SetVolume(50));
  EXPECT_EQ(ESP_OK, audio.SetVolume(130));
  EXPECT_EQ((std::vector<int>{35, 0, 50, 100}), fake_state::codec().volumes);
}

TEST_F(AudioOutTest, SetVolumeReportsFailure)
{
  AudioOut audio(MakeConfig());
  ASSERT_EQ(ESP_OK, audio.Start());
  fake_state::codec().volume_result = ESP_CODEC_DEV_DRV_ERR;
  EXPECT_EQ(ESP_FAIL, audio.SetVolume(50));
}
