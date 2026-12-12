// fake: driver/i2s_std.h（ユニットテスト用。チャネルの作成と、標準形式の設定。
// 設定のマクロの既定値は、本物（ESP-IDF 5.5）に合わせてある）
#ifndef FAKES__DRIVER__I2S_STD_H_
#define FAKES__DRIVER__I2S_STD_H_

#include <cstdint>

#include "driver/gpio.h"
#include "driver/i2s_types.h"
#include "esp_err.h"

#define I2S_GPIO_UNUSED GPIO_NUM_NC

typedef struct {
  i2s_port_t id;
  i2s_role_t role;
  uint32_t dma_desc_num;
  uint32_t dma_frame_num;
  bool auto_clear;
} i2s_chan_config_t;

typedef struct {
  uint32_t sample_rate_hz;
  int mclk_multiple;
} i2s_std_clk_config_t;

typedef struct {
  i2s_data_bit_width_t data_bit_width;
  i2s_slot_mode_t slot_mode;
  bool bit_shift;
} i2s_std_slot_config_t;

typedef struct {
  gpio_num_t mclk;
  gpio_num_t bclk;
  gpio_num_t ws;
  gpio_num_t dout;
  gpio_num_t din;
} i2s_std_gpio_config_t;

typedef struct {
  i2s_std_clk_config_t clk_cfg;
  i2s_std_slot_config_t slot_cfg;
  i2s_std_gpio_config_t gpio_cfg;
} i2s_std_config_t;

inline i2s_chan_config_t FakeI2sChannelDefaultConfig(i2s_port_t id, i2s_role_t role)
{
  i2s_chan_config_t config = {};
  config.id = id;
  config.role = role;
  config.dma_desc_num = 6;
  config.dma_frame_num = 240;
  config.auto_clear = false;
  return config;
}

inline i2s_std_clk_config_t FakeI2sStdClkDefaultConfig(uint32_t rate)
{
  i2s_std_clk_config_t config = {};
  config.sample_rate_hz = rate;
  config.mclk_multiple = 256;
  return config;
}

inline i2s_std_slot_config_t FakeI2sStdPhilipsSlotDefaultConfig(i2s_data_bit_width_t bits, i2s_slot_mode_t mode)
{
  i2s_std_slot_config_t config = {};
  config.data_bit_width = bits;
  config.slot_mode = mode;
  config.bit_shift = true;
  return config;
}

#define I2S_CHANNEL_DEFAULT_CONFIG(i2s_num, i2s_role) FakeI2sChannelDefaultConfig(i2s_num, i2s_role)
#define I2S_STD_CLK_DEFAULT_CONFIG(rate) FakeI2sStdClkDefaultConfig(rate)
#define I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(bits, mode) FakeI2sStdPhilipsSlotDefaultConfig(bits, mode)

esp_err_t i2s_new_channel(const i2s_chan_config_t * config, i2s_chan_handle_t * tx, i2s_chan_handle_t * rx);
esp_err_t i2s_channel_init_std_mode(i2s_chan_handle_t handle, const i2s_std_config_t * config);
esp_err_t i2s_channel_enable(i2s_chan_handle_t handle);
esp_err_t i2s_channel_disable(i2s_chan_handle_t handle);
esp_err_t i2s_del_channel(i2s_chan_handle_t handle);

#endif  // FAKES__DRIVER__I2S_STD_H_
