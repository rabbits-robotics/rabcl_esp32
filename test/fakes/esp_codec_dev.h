// fake: esp_codec_dev.h（ユニットテスト用。出力のデバイスだけ。書かれたサンプルは fake_state::codec() に残る）
#ifndef FAKES__ESP_CODEC_DEV_H_
#define FAKES__ESP_CODEC_DEV_H_

#include <cstdint>

#include "esp_err.h"

#define ESP_CODEC_DEV_OK 0
#define ESP_CODEC_DEV_DRV_ERR ESP_FAIL
#define ESP_CODEC_DEV_WRITE_FAIL 0x10D

typedef enum {
  ESP_CODEC_DEV_TYPE_NONE = 0,
  ESP_CODEC_DEV_TYPE_IN = 1,
  ESP_CODEC_DEV_TYPE_OUT = 2,
  ESP_CODEC_DEV_TYPE_IN_OUT = 3
} esp_codec_dev_type_t;

typedef enum {
  ESP_CODEC_DEV_WORK_MODE_NONE = 0,
  ESP_CODEC_DEV_WORK_MODE_ADC = 1,
  ESP_CODEC_DEV_WORK_MODE_DAC = 2,
  ESP_CODEC_DEV_WORK_MODE_BOTH = 3
} esp_codec_dec_work_mode_t;

typedef struct {
  uint8_t bits_per_sample;
  uint8_t channel;
  uint16_t channel_mask;
  uint32_t sample_rate;
  int mclk_multiple;
} esp_codec_dev_sample_info_t;

// 口（インターフェース）の実体。偽物では、区別のための番号だけを持つ
struct audio_codec_data_if_t
{
  int id;
};
struct audio_codec_ctrl_if_t
{
  int id;
};
struct audio_codec_gpio_if_t
{
  int id;
};
struct audio_codec_if_t
{
  int id;
};

typedef void * esp_codec_dev_handle_t;

typedef struct {
  esp_codec_dev_type_t dev_type;
  const audio_codec_if_t * codec_if;
  const audio_codec_data_if_t * data_if;
} esp_codec_dev_cfg_t;

esp_codec_dev_handle_t esp_codec_dev_new(esp_codec_dev_cfg_t * config);
int esp_codec_dev_open(esp_codec_dev_handle_t codec, esp_codec_dev_sample_info_t * sample_info);
int esp_codec_dev_write(esp_codec_dev_handle_t codec, void * data, int len);
int esp_codec_dev_set_out_vol(esp_codec_dev_handle_t codec, int volume);
int esp_codec_dev_close(esp_codec_dev_handle_t codec);
void esp_codec_dev_delete(esp_codec_dev_handle_t codec);

int audio_codec_delete_codec_if(const audio_codec_if_t * codec_if);
int audio_codec_delete_ctrl_if(const audio_codec_ctrl_if_t * ctrl_if);
int audio_codec_delete_gpio_if(const audio_codec_gpio_if_t * gpio_if);
int audio_codec_delete_data_if(const audio_codec_data_if_t * data_if);

#endif  // FAKES__ESP_CODEC_DEV_H_
