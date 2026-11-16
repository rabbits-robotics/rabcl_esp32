#ifndef RABCL_ESP32__PWM_OUT_HPP_
#define RABCL_ESP32__PWM_OUT_HPP_

#include <cstdint>

#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_err.h>

namespace rabcl_esp32
{

struct PwmOutConfig
{
  gpio_num_t pin = GPIO_NUM_NC;
  ledc_timer_t timer = LEDC_TIMER_0;        // 同じ周波数 / 分解能なら複数の PwmOut で共有してよい
  ledc_channel_t channel = LEDC_CHANNEL_0;
  uint32_t freq_hz = 50;                    // サーボ / ESC の標準
  ledc_timer_bit_t resolution = LEDC_TIMER_14_BIT;  // 50 Hz で 1 LSB ≈ 1.22 us
  uint32_t initial_us = 0;                  // Start() 直後に出すパルス幅（0 = Low のまま）
};

// LEDC 1 チャネル分のパルス幅出力（ESC / サーボ向け）。コンストラクタはハードを触らず、
// Start() でタイマーとチャネルを設定して initial_us を出す。幅は SetPulseUs で変える。
class PwmOut
{
public:
  explicit PwmOut(const PwmOutConfig & config);

  esp_err_t Start();                  // 2 回目は ESP_ERR_INVALID_STATE
  esp_err_t SetPulseUs(uint32_t us);  // 未 Start は ESP_ERR_INVALID_STATE、周期を超える幅は ESP_ERR_INVALID_ARG
  uint32_t pulse_us() const {return pulse_us_;}
  uint32_t DutyFor(uint32_t us) const;  // us → duty（四捨五入）。周期いっぱいで 2^resolution
  uint32_t period_us() const {return 1000000u / config_.freq_hz;}

private:
  PwmOutConfig config_;
  bool started_ = false;
  uint32_t pulse_us_ = 0;
};

}  // namespace rabcl_esp32

#endif  // RABCL_ESP32__PWM_OUT_HPP_
