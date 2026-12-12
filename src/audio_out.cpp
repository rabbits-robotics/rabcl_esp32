#include "rabcl_esp32/audio_out.hpp"

#include <driver/i2s_std.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace rabcl_esp32
{

namespace
{

// コーデックは、電源を入れた直後は I2C に応答しないことがある。応答するまで待ち、この時間で打ち切る
constexpr int64_t CODEC_RETRY_LIMIT_US = 1000000;
constexpr uint32_t CODEC_RETRY_WAIT_MS = 10;
constexpr int CODEC_PROBE_TIMEOUT_MS = 20;

// 送信バッファ（DMA）。フレーム数 × 個数 = 1024 フレーム = 21.3 ms。
// フレーム数は、ドライバがバッファを 64 バイトの倍数に揃えるので、それに合う値にしてある
constexpr uint32_t DMA_FRAME_NUM = 256;
constexpr uint32_t DMA_DESC_NUM = 4;
static_assert(
  DMA_FRAME_NUM * DMA_DESC_NUM * 1000 <= AUDIO_SAMPLE_RATE_HZ * AUDIO_BUFFER_MS,
  "AUDIO_BUFFER_MS must cover the DMA buffer");

}  // namespace

AudioOut::AudioOut(const AudioOutConfig & config)
: config_(config)
{
}

esp_err_t AudioOut::Start()
{
  if (started_) {
    return ESP_ERR_INVALID_STATE;
  }
  if (config_.i2c_bus == nullptr) {
    return ESP_ERR_INVALID_ARG;
  }

  const int64_t start_us = esp_timer_get_time();
  esp_err_t err = ESP_OK;
  while (true) {
    err = i2c_master_probe(config_.i2c_bus, config_.i2c_addr, CODEC_PROBE_TIMEOUT_MS);
    if (err == ESP_OK || esp_timer_get_time() - start_us >= CODEC_RETRY_LIMIT_US) {
      break;
    }
    vTaskDelay(pdMS_TO_TICKS(CODEC_RETRY_WAIT_MS));
  }
  if (err != ESP_OK) {
    return ESP_ERR_NOT_FOUND;
  }

  // I2S。マスター、標準（Philips）形式。書き込みが途切れたときは無音を出す
  i2s_chan_config_t chan_config = I2S_CHANNEL_DEFAULT_CONFIG(config_.i2s_port, I2S_ROLE_MASTER);
  chan_config.dma_desc_num = DMA_DESC_NUM;
  chan_config.dma_frame_num = DMA_FRAME_NUM;
  chan_config.auto_clear = true;
  err = i2s_new_channel(&chan_config, &tx_, nullptr);
  if (err != ESP_OK) {
    tx_ = nullptr;
    return err;
  }
  i2s_std_config_t std_config = {};
  std_config.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE_HZ);
  std_config.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
  std_config.gpio_cfg.mclk = config_.mclk;
  std_config.gpio_cfg.bclk = config_.bclk;
  std_config.gpio_cfg.ws = config_.ws;
  std_config.gpio_cfg.dout = config_.dout;
  std_config.gpio_cfg.din = I2S_GPIO_UNUSED;
  err = i2s_channel_init_std_mode(tx_, &std_config);
  if (err == ESP_OK) {
    // 有効にしておく。コーデックのライブラリは、開くときに一度止めてから設定し直す
    err = i2s_channel_enable(tx_);
  }
  if (err != ESP_OK) {
    Cleanup();
    return err;
  }

  // コーデック。MCLK を使う。アンプのピンは、コーデックに任せない（呼ぶ側が入り切りする）
  audio_codec_i2s_cfg_t i2s_cfg = {};
  i2s_cfg.port = static_cast<uint8_t>(config_.i2s_port);
  i2s_cfg.tx_handle = tx_;
  data_if_ = audio_codec_new_i2s_data(&i2s_cfg);

  audio_codec_i2c_cfg_t i2c_cfg = {};
  i2c_cfg.addr = static_cast<uint8_t>(config_.i2c_addr << 1);  // ライブラリには、1 ビットずらした形で渡す
  i2c_cfg.bus_handle = config_.i2c_bus;
  ctrl_if_ = audio_codec_new_i2c_ctrl(&i2c_cfg);

  gpio_if_ = audio_codec_new_gpio();
  if (data_if_ == nullptr || ctrl_if_ == nullptr || gpio_if_ == nullptr) {
    Cleanup();
    return ESP_FAIL;
  }

  es8311_codec_cfg_t es8311_cfg = {};
  es8311_cfg.ctrl_if = ctrl_if_;
  es8311_cfg.gpio_if = gpio_if_;
  es8311_cfg.codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC;
  es8311_cfg.pa_pin = -1;
  es8311_cfg.pa_reverted = false;
  es8311_cfg.use_mclk = true;
  codec_if_ = es8311_codec_new(&es8311_cfg);
  if (codec_if_ == nullptr) {
    Cleanup();
    return ESP_FAIL;
  }

  esp_codec_dev_cfg_t dev_cfg = {};
  dev_cfg.dev_type = ESP_CODEC_DEV_TYPE_OUT;
  dev_cfg.codec_if = codec_if_;
  dev_cfg.data_if = data_if_;
  dev_ = esp_codec_dev_new(&dev_cfg);
  if (dev_ == nullptr) {
    Cleanup();
    return ESP_FAIL;
  }

  esp_codec_dev_sample_info_t sample_info = {};
  sample_info.bits_per_sample = static_cast<uint8_t>(AUDIO_BITS_PER_SAMPLE);
  sample_info.channel = static_cast<uint8_t>(AUDIO_CHANNELS);
  sample_info.sample_rate = AUDIO_SAMPLE_RATE_HZ;
  if (esp_codec_dev_open(dev_, &sample_info) != ESP_CODEC_DEV_OK) {
    Cleanup();
    return ESP_FAIL;
  }

  started_ = true;
  SetVolume(config_.volume_percent);
  return ESP_OK;
}

esp_err_t AudioOut::Write(const int16_t * samples, size_t count)
{
  if (!started_) {
    return ESP_ERR_INVALID_STATE;
  }
  if (count == 0) {
    return ESP_OK;
  }
  // ライブラリの引数は const ではないが、中身は書き換えない
  const int ret = esp_codec_dev_write(dev_, const_cast<int16_t *>(samples), static_cast<int>(count * sizeof(int16_t)));
  return ret == ESP_CODEC_DEV_OK ? ESP_OK : ESP_FAIL;
}

esp_err_t AudioOut::SetVolume(int percent)
{
  if (!started_) {
    return ESP_ERR_INVALID_STATE;
  }
  if (percent < 0) {
    percent = 0;
  }
  if (percent > 100) {
    percent = 100;
  }
  return esp_codec_dev_set_out_vol(dev_, percent) == ESP_CODEC_DEV_OK ? ESP_OK : ESP_FAIL;
}

void AudioOut::Cleanup()
{
  if (dev_ != nullptr) {
    esp_codec_dev_close(dev_);
    esp_codec_dev_delete(dev_);
    dev_ = nullptr;
  }
  if (codec_if_ != nullptr) {
    audio_codec_delete_codec_if(codec_if_);
    codec_if_ = nullptr;
  }
  if (ctrl_if_ != nullptr) {
    audio_codec_delete_ctrl_if(ctrl_if_);
    ctrl_if_ = nullptr;
  }
  if (gpio_if_ != nullptr) {
    audio_codec_delete_gpio_if(gpio_if_);
    gpio_if_ = nullptr;
  }
  if (data_if_ != nullptr) {
    audio_codec_delete_data_if(data_if_);
    data_if_ = nullptr;
  }
  if (tx_ != nullptr) {
    i2s_channel_disable(tx_);  // 有効なままだと消せない。止まっているときのエラーは無視する
    i2s_del_channel(tx_);
    tx_ = nullptr;
  }
}

}  // namespace rabcl_esp32
