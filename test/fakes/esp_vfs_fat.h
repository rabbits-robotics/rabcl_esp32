// fake: esp_vfs_fat.h（ユニットテスト用。マウントは記録するだけで、ファイルシステムを触らない）
#ifndef FAKES__ESP_VFS_FAT_H_
#define FAKES__ESP_VFS_FAT_H_

#include <cstddef>

#include "driver/sdspi_host.h"
#include "esp_err.h"
#include "sd_protocol_types.h"

typedef struct {
  bool format_if_mount_failed;
  int max_files;
  size_t allocation_unit_size;
} esp_vfs_fat_mount_config_t;
typedef esp_vfs_fat_mount_config_t esp_vfs_fat_sdmmc_mount_config_t;

esp_err_t esp_vfs_fat_sdspi_mount(
  const char * base_path, const sdmmc_host_t * host, const sdspi_device_config_t * device,
  const esp_vfs_fat_mount_config_t * mount_config, sdmmc_card_t ** card);

#endif  // FAKES__ESP_VFS_FAT_H_
