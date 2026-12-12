// microSD（SPI）を FAT でマウントする
#ifndef RABCL_ESP32__SD_CARD_HPP_
#define RABCL_ESP32__SD_CARD_HPP_

#include <driver/gpio.h>
#include <esp_err.h>
#include <hal/spi_types.h>
#include <sd_protocol_types.h>

namespace rabcl_esp32
{

struct SdCardConfig
{
  spi_host_device_t host = SPI2_HOST;
  gpio_num_t cs = GPIO_NUM_NC;
  gpio_num_t mosi = GPIO_NUM_NC;
  gpio_num_t miso = GPIO_NUM_NC;
  gpio_num_t clk = GPIO_NUM_NC;
  int max_freq_khz = 20000;
  const char * mount_point = "/sdcard";
};

// コンストラクタはハードを触らない。Start() で SPI のバスを作ってマウントする
class SdCard
{
public:
  explicit SdCard(const SdCardConfig & config);

  // 失敗したら、SPI のバスを解放してエラーを返す。やり直さない。フォーマットもしない。
  // カードの抜き差しは見ない。成功したあとの 2 回目は ESP_ERR_INVALID_STATE
  esp_err_t Start();
  bool mounted() const {return mounted_;}

private:
  SdCardConfig config_;
  bool mounted_ = false;
  sdmmc_card_t * card_ = nullptr;
};

}  // namespace rabcl_esp32

#endif  // RABCL_ESP32__SD_CARD_HPP_
