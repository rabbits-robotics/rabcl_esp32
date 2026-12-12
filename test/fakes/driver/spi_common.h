// fake: driver/spi_common.h（ユニットテスト用。バスの作成と解放）
#ifndef FAKES__DRIVER__SPI_COMMON_H_
#define FAKES__DRIVER__SPI_COMMON_H_

#include "esp_err.h"
#include "hal/spi_types.h"

typedef enum { SPI_DMA_DISABLED = 0, SPI_DMA_CH1 = 1, SPI_DMA_CH2 = 2, SPI_DMA_CH_AUTO = 3 } spi_dma_chan_t;

typedef struct {
  int mosi_io_num;
  int miso_io_num;
  int sclk_io_num;
  int quadwp_io_num;
  int quadhd_io_num;
  int max_transfer_sz;
} spi_bus_config_t;

esp_err_t spi_bus_initialize(spi_host_device_t host, const spi_bus_config_t * config, spi_dma_chan_t dma);
esp_err_t spi_bus_free(spi_host_device_t host);

#endif  // FAKES__DRIVER__SPI_COMMON_H_
