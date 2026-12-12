#include "rabcl_esp32/sd_card.hpp"

#include <driver/sdspi_host.h>
#include <driver/spi_common.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>

namespace rabcl_esp32
{

namespace
{

constexpr int SPI_MAX_TRANSFER_BYTES = 2048;  // SPI の 1 回の転送の上限
constexpr int MAX_OPEN_FILES = 4;

}  // namespace

SdCard::SdCard(const SdCardConfig & config)
: config_(config)
{
}

esp_err_t SdCard::Start()
{
  if (mounted_) {
    return ESP_ERR_INVALID_STATE;
  }

  spi_bus_config_t bus_config = {};
  bus_config.mosi_io_num = config_.mosi;
  bus_config.miso_io_num = config_.miso;
  bus_config.sclk_io_num = config_.clk;
  bus_config.quadwp_io_num = GPIO_NUM_NC;
  bus_config.quadhd_io_num = GPIO_NUM_NC;
  bus_config.max_transfer_sz = SPI_MAX_TRANSFER_BYTES;
  esp_err_t err = spi_bus_initialize(config_.host, &bus_config, SDSPI_DEFAULT_DMA);
  if (err != ESP_OK) {
    return err;
  }

  sdmmc_host_t host = SDSPI_HOST_DEFAULT();
  host.slot = config_.host;
  host.max_freq_khz = config_.max_freq_khz;

  sdspi_device_config_t device_config = SDSPI_DEVICE_CONFIG_DEFAULT();
  device_config.gpio_cs = config_.cs;
  device_config.host_id = config_.host;

  esp_vfs_fat_sdmmc_mount_config_t mount_config = {};
  mount_config.format_if_mount_failed = false;
  mount_config.max_files = MAX_OPEN_FILES;

  err = esp_vfs_fat_sdspi_mount(config_.mount_point, &host, &device_config, &mount_config, &card_);
  if (err != ESP_OK) {
    card_ = nullptr;
    spi_bus_free(config_.host);
    return err;
  }
  mounted_ = true;
  return ESP_OK;
}

}  // namespace rabcl_esp32
