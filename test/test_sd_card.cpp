#include <gtest/gtest.h>

#include "fake_state.hpp"
#include "rabcl_esp32/sd_card.hpp"

using rabcl_esp32::SdCard;
using rabcl_esp32::SdCardConfig;

namespace
{

class SdCardTest : public ::testing::Test
{
protected:
  void SetUp() override {fake_state::Reset();}
  void TearDown() override {fake_state::Reset();}

  SdCardConfig MakeConfig()
  {
    SdCardConfig config;
    config.host = SPI3_HOST;
    config.cs = GPIO_NUM_42;
    config.mosi = GPIO_NUM_44;
    config.miso = GPIO_NUM_39;
    config.clk = GPIO_NUM_43;
    config.max_freq_khz = 10000;
    config.mount_point = "/card";
    return config;
  }
};

}  // namespace

TEST_F(SdCardTest, ConstructorDoesNotTouchHardware)
{
  SdCard card(MakeConfig());
  EXPECT_FALSE(card.mounted());
  EXPECT_EQ(0, fake_state::sd().bus_init_calls);
  EXPECT_EQ(0, fake_state::sd().mount_calls);
}

TEST_F(SdCardTest, DefaultMountPointIsSdcard)
{
  EXPECT_STREQ("/sdcard", SdCardConfig().mount_point);
}

TEST_F(SdCardTest, StartConfiguresTheBusAndMounts)
{
  SdCard card(MakeConfig());
  EXPECT_EQ(ESP_OK, card.Start());
  EXPECT_TRUE(card.mounted());

  const auto & sd = fake_state::sd();
  EXPECT_EQ(1, sd.bus_init_calls);
  EXPECT_EQ(SPI3_HOST, sd.bus_host);
  EXPECT_EQ(SDSPI_DEFAULT_DMA, sd.bus_dma);
  EXPECT_EQ(44, sd.bus_config.mosi_io_num);
  EXPECT_EQ(39, sd.bus_config.miso_io_num);
  EXPECT_EQ(43, sd.bus_config.sclk_io_num);
  EXPECT_EQ(-1, sd.bus_config.quadwp_io_num);
  EXPECT_EQ(-1, sd.bus_config.quadhd_io_num);
  EXPECT_EQ(2048, sd.bus_config.max_transfer_sz);

  EXPECT_EQ(1, sd.mount_calls);
  EXPECT_EQ("/card", sd.mount_point);
  EXPECT_EQ(SPI3_HOST, sd.host.slot);
  EXPECT_EQ(10000, sd.host.max_freq_khz);
  EXPECT_EQ(SPI3_HOST, sd.device.host_id);
  EXPECT_EQ(GPIO_NUM_42, sd.device.gpio_cs);
  EXPECT_FALSE(sd.mount_config.format_if_mount_failed);  // 読めないカードを、勝手にフォーマットしない
  EXPECT_EQ(4, sd.mount_config.max_files);
  EXPECT_EQ(0, sd.bus_free_calls);
}

TEST_F(SdCardTest, BusFailureSkipsTheMount)
{
  fake_state::sd().bus_init_result = ESP_ERR_INVALID_STATE;
  SdCard card(MakeConfig());
  EXPECT_EQ(ESP_ERR_INVALID_STATE, card.Start());
  EXPECT_FALSE(card.mounted());
  EXPECT_EQ(0, fake_state::sd().mount_calls);
  EXPECT_EQ(0, fake_state::sd().bus_free_calls);
}

TEST_F(SdCardTest, MountFailureFreesTheBus)
{
  fake_state::sd().mount_result = ESP_ERR_TIMEOUT;
  SdCard card(MakeConfig());
  EXPECT_EQ(ESP_ERR_TIMEOUT, card.Start());
  EXPECT_FALSE(card.mounted());
  EXPECT_EQ(1, fake_state::sd().bus_free_calls);
  EXPECT_EQ(SPI3_HOST, fake_state::sd().freed_host);
}

TEST_F(SdCardTest, SecondStartIsRejected)
{
  SdCard card(MakeConfig());
  ASSERT_EQ(ESP_OK, card.Start());
  EXPECT_EQ(ESP_ERR_INVALID_STATE, card.Start());
  EXPECT_TRUE(card.mounted());
  EXPECT_EQ(1, fake_state::sd().bus_init_calls);
  EXPECT_EQ(1, fake_state::sd().mount_calls);
}

TEST_F(SdCardTest, StartCanBeRetriedAfterAFailure)
{
  SdCard card(MakeConfig());
  fake_state::sd().mount_result = ESP_ERR_TIMEOUT;
  ASSERT_EQ(ESP_ERR_TIMEOUT, card.Start());
  fake_state::sd().mount_result = ESP_OK;
  EXPECT_EQ(ESP_OK, card.Start());
  EXPECT_TRUE(card.mounted());
  EXPECT_EQ(2, fake_state::sd().bus_init_calls);
  EXPECT_EQ(1, fake_state::sd().bus_free_calls);
}
