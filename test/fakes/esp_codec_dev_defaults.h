// fake: esp_codec_dev_defaults.h（ユニットテスト用。I2S / I2C / GPIO の口と、ES8311）
#ifndef FAKES__ESP_CODEC_DEV_DEFAULTS_H_
#define FAKES__ESP_CODEC_DEV_DEFAULTS_H_

#include <cstdint>

#include "esp_codec_dev.h"

typedef struct {
  uint8_t port;
  uint8_t addr;       // 8 ビットの形（7 ビットのアドレスを 1 ビットずらしたもの）
  void * bus_handle;
  int clock_speed_hz;
} audio_codec_i2c_cfg_t;

typedef struct {
  uint8_t port;
  void * rx_handle;
  void * tx_handle;
  int clk_src;
} audio_codec_i2s_cfg_t;

typedef struct {
  const audio_codec_ctrl_if_t * ctrl_if;
  const audio_codec_gpio_if_t * gpio_if;
  esp_codec_dec_work_mode_t codec_mode;
  int16_t pa_pin;
  bool pa_reverted;
  bool master_mode;
  bool use_mclk;
} es8311_codec_cfg_t;

const audio_codec_gpio_if_t * audio_codec_new_gpio(void);
const audio_codec_ctrl_if_t * audio_codec_new_i2c_ctrl(audio_codec_i2c_cfg_t * config);
const audio_codec_data_if_t * audio_codec_new_i2s_data(audio_codec_i2s_cfg_t * config);
const audio_codec_if_t * es8311_codec_new(es8311_codec_cfg_t * config);

#endif  // FAKES__ESP_CODEC_DEV_DEFAULTS_H_
