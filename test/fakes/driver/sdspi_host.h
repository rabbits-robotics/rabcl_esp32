// fake: driver/sdspi_host.h（ユニットテスト用。設定のマクロの既定値は、本物に合わせてある）
#ifndef FAKES__DRIVER__SDSPI_HOST_H_
#define FAKES__DRIVER__SDSPI_HOST_H_

#include "driver/gpio.h"
#include "driver/spi_common.h"
#include "hal/spi_types.h"
#include "sd_protocol_types.h"

#define SDSPI_DEFAULT_DMA SPI_DMA_CH_AUTO

typedef struct {
  spi_host_device_t host_id;
  gpio_num_t gpio_cs;
  gpio_num_t gpio_cd;
  gpio_num_t gpio_wp;
  gpio_num_t gpio_int;
} sdspi_device_config_t;

inline sdmmc_host_t FakeSdspiHostDefault()
{
  sdmmc_host_t host = {};
  host.slot = SPI2_HOST;
  host.max_freq_khz = 20000;
  return host;
}

inline sdspi_device_config_t FakeSdspiDeviceConfigDefault()
{
  sdspi_device_config_t config = {};
  config.host_id = SPI2_HOST;
  config.gpio_cs = GPIO_NUM_13;
  config.gpio_cd = GPIO_NUM_NC;
  config.gpio_wp = GPIO_NUM_NC;
  config.gpio_int = GPIO_NUM_NC;
  return config;
}

#define SDSPI_HOST_DEFAULT() FakeSdspiHostDefault()
#define SDSPI_DEVICE_CONFIG_DEFAULT() FakeSdspiDeviceConfigDefault()

#endif  // FAKES__DRIVER__SDSPI_HOST_H_
