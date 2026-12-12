// コーデック（ES8311）と I2S での音の出力
//
// PCM（sound_format.hpp の形式）を書き込む口。コーデックの制御は、既にある I2C のバスを共有する。
// コーデックの電源とスピーカーのアンプは扱わない。Start() の前に、呼ぶ側がコーデックの電源を入れておく。
#ifndef RABCL_ESP32__AUDIO_OUT_HPP_
#define RABCL_ESP32__AUDIO_OUT_HPP_

#include <cstddef>
#include <cstdint>

#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <driver/i2s_types.h>
#include <esp_err.h>

#include <esp_codec_dev.h>
#include <esp_codec_dev_defaults.h>

#include "rabcl_esp32/sound_format.hpp"

namespace rabcl_esp32
{

// I2S の送信バッファの長さ。書き込んだ音は、最大でこの時間だけ遅れてスピーカーから出る
constexpr uint32_t AUDIO_BUFFER_MS = 22;

struct AudioOutConfig
{
  i2c_master_bus_handle_t i2c_bus = nullptr;   // コーデックの制御に使う、既にあるバス
  uint8_t i2c_addr = 0;                        // 7 ビット
  i2s_port_t i2s_port = I2S_NUM_0;
  gpio_num_t mclk = GPIO_NUM_NC;
  gpio_num_t bclk = GPIO_NUM_NC;
  gpio_num_t ws = GPIO_NUM_NC;
  gpio_num_t dout = GPIO_NUM_NC;
  int volume_percent = 70;                     // Start() の直後の音量
};

// コンストラクタはハードを触らない。Start() で I2S とコーデックを初期化する
class AudioOut
{
public:
  explicit AudioOut(const AudioOutConfig & config);

  // コーデックが I2C に応答するまで、最大で約 1 秒待つ。応答しなければ ESP_ERR_NOT_FOUND。
  // i2c_bus が nullptr なら ESP_ERR_INVALID_ARG、成功したあとの 2 回目は ESP_ERR_INVALID_STATE
  esp_err_t Start();
  // 送信バッファに空きができるまでブロックする。未 Start は ESP_ERR_INVALID_STATE
  esp_err_t Write(const int16_t * samples, size_t count);
  esp_err_t SetVolume(int percent);  // 0〜100。範囲の外は丸める
  bool ok() const {return started_;}

private:
  void Cleanup();

  AudioOutConfig config_;
  bool started_ = false;
  i2s_chan_handle_t tx_ = nullptr;
  const audio_codec_data_if_t * data_if_ = nullptr;
  const audio_codec_ctrl_if_t * ctrl_if_ = nullptr;
  const audio_codec_gpio_if_t * gpio_if_ = nullptr;
  const audio_codec_if_t * codec_if_ = nullptr;
  esp_codec_dev_handle_t dev_ = nullptr;
};

}  // namespace rabcl_esp32

#endif  // RABCL_ESP32__AUDIO_OUT_HPP_
