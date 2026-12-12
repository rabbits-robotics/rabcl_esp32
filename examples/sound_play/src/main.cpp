// rabcl_esp32 example: microSD の WAV を鳴らす
// ES8311（制御は I2C、音は I2S）と、SPI の microSD がつながった基板で使う。
// 起動したら BOOT_FILE を 1 回鳴らし、そのあと 30 秒ごとに、警告音を 3 秒入れる。5 秒ごとに状態を出す。
//
// コーデックの電源とスピーカーのアンプは、基板ごとに入れ方が違うので、この例には入っていない。
// SoundPlayer::Start() の前にコーデックの電源を入れ、アンプは SoundPlayerConfig::set_amp で入り切りする。
// 音のファイルは、48 kHz、16 ビット、モノラルの WAV を、microSD の SOUND_DIR の下に置く。
#include <driver/i2c_master.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <rabcl_esp32/sound_player.hpp>

namespace
{

constexpr const char * TAG = "main";

// ピンとアドレス（例: M5Stack CoreP4X）。使う基板に合わせて変える
constexpr i2c_port_num_t I2C_PORT = I2C_NUM_0;
constexpr gpio_num_t I2C_SDA_PIN = GPIO_NUM_11;
constexpr gpio_num_t I2C_SCL_PIN = GPIO_NUM_9;
constexpr uint8_t CODEC_I2C_ADDR = 0x18;
constexpr gpio_num_t I2S_MCLK_PIN = GPIO_NUM_2;
constexpr gpio_num_t I2S_BCLK_PIN = GPIO_NUM_6;
constexpr gpio_num_t I2S_WS_PIN = GPIO_NUM_4;
constexpr gpio_num_t I2S_DOUT_PIN = GPIO_NUM_3;
constexpr spi_host_device_t SD_SPI_HOST = SPI3_HOST;
constexpr gpio_num_t SD_SPI_CS_PIN = GPIO_NUM_50;
constexpr gpio_num_t SD_SPI_MOSI_PIN = GPIO_NUM_7;
constexpr gpio_num_t SD_SPI_MISO_PIN = GPIO_NUM_8;
constexpr gpio_num_t SD_SPI_CLK_PIN = GPIO_NUM_10;

// 音のファイル（例）。SOUND_DIR からの相対パス
constexpr const char * SOUND_DIR = "/sdcard/sound";
constexpr const char * BOOT_FILE = "boot.wav";
constexpr const char * WARNING_FILE = "warning.wav";  // 無ければ、ブザー音で代わりに鳴る
constexpr int VOLUME_PERCENT = 50;

constexpr TickType_t STATUS_PERIOD = pdMS_TO_TICKS(5000);
constexpr int WARNING_EVERY = 6;                           // STATUS_PERIOD の何回ごとに、警告を入れるか
constexpr TickType_t WARNING_LENGTH = pdMS_TO_TICKS(3000);

using rabcl_esp32::SoundPlayer;
using rabcl_esp32::SoundPlayerConfig;
using rabcl_esp32::SoundStatus;

SoundPlayerConfig MakeSoundConfig(i2c_master_bus_handle_t bus)
{
  SoundPlayerConfig config;
  config.audio.i2c_bus = bus;
  config.audio.i2c_addr = CODEC_I2C_ADDR;
  config.audio.mclk = I2S_MCLK_PIN;
  config.audio.bclk = I2S_BCLK_PIN;
  config.audio.ws = I2S_WS_PIN;
  config.audio.dout = I2S_DOUT_PIN;
  config.audio.volume_percent = VOLUME_PERCENT;
  config.sd.host = SD_SPI_HOST;
  config.sd.cs = SD_SPI_CS_PIN;
  config.sd.mosi = SD_SPI_MOSI_PIN;
  config.sd.miso = SD_SPI_MISO_PIN;
  config.sd.clk = SD_SPI_CLK_PIN;
  config.sound_dir = SOUND_DIR;
  config.warning_file = WARNING_FILE;
  // 基板のアンプを入り切りする処理を、ここに書く。切り替えられたら true を返す
  config.set_amp = [](bool on) {
      ESP_LOGI(TAG, "amp %s", on ? "on" : "off");
      return true;
    };
  return config;
}

}  // namespace

extern "C" void app_main()
{
  i2c_master_bus_config_t bus_config = {};
  bus_config.i2c_port = I2C_PORT;
  bus_config.sda_io_num = I2C_SDA_PIN;
  bus_config.scl_io_num = I2C_SCL_PIN;
  bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
  bus_config.glitch_ignore_cnt = 7;
  bus_config.flags.enable_internal_pullup = true;
  i2c_master_bus_handle_t bus = nullptr;
  ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &bus));

  // コーデックと microSD の初期化は、SoundPlayer のタスクの中で行われる。Start() は待たない
  static SoundPlayer player(MakeSoundConfig(bus));
  ESP_ERROR_CHECK(player.Start());
  player.Play(BOOT_FILE);

  int count = 0;
  while (true) {
    vTaskDelay(STATUS_PERIOD);
    const SoundStatus status = player.status();
    ESP_LOGI(TAG, "codec=%d sd=%d warning=%d from_file=%d played=%lu failed=%lu stack_free=%lu",
      status.codec_ok ? 1 : 0, status.sd_mounted ? 1 : 0, status.warning_on ? 1 : 0,
      status.warning_from_file ? 1 : 0, static_cast<unsigned long>(status.files_played),
      static_cast<unsigned long>(status.files_failed), static_cast<unsigned long>(status.stack_free_bytes));

    if (++count % WARNING_EVERY == 0) {
      player.SetWarning(true);
      vTaskDelay(WARNING_LENGTH);
      player.SetWarning(false);
    }
  }
}
