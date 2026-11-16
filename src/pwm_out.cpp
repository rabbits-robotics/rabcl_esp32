#include "rabcl_esp32/pwm_out.hpp"

namespace rabcl_esp32
{

PwmOut::PwmOut(const PwmOutConfig & config) : config_(config) {}

esp_err_t PwmOut::Start()
{
  if (started_) {
    return ESP_ERR_INVALID_STATE;
  }
  ledc_timer_config_t timer = {};
  timer.speed_mode = LEDC_LOW_SPEED_MODE;
  timer.duty_resolution = config_.resolution;
  timer.timer_num = config_.timer;
  timer.freq_hz = config_.freq_hz;
  timer.clk_cfg = LEDC_AUTO_CLK;
  timer.deconfigure = false;
  esp_err_t err = ledc_timer_config(&timer);
  if (err != ESP_OK) {
    return err;
  }
  ledc_channel_config_t channel = {};
  channel.gpio_num = static_cast<int>(config_.pin);
  channel.speed_mode = LEDC_LOW_SPEED_MODE;
  channel.channel = config_.channel;
  channel.intr_type = LEDC_INTR_DISABLE;
  channel.timer_sel = config_.timer;
  channel.duty = DutyFor(config_.initial_us);
  channel.hpoint = 0;
  channel.flags.output_invert = 0;
  err = ledc_channel_config(&channel);
  if (err != ESP_OK) {
    return err;
  }
  pulse_us_ = config_.initial_us;
  started_ = true;
  return ESP_OK;
}

esp_err_t PwmOut::SetPulseUs(uint32_t us)
{
  if (!started_) {
    return ESP_ERR_INVALID_STATE;
  }
  if (us > period_us()) {
    return ESP_ERR_INVALID_ARG;
  }
  esp_err_t err = ledc_set_duty(LEDC_LOW_SPEED_MODE, config_.channel, DutyFor(us));
  if (err != ESP_OK) {
    return err;
  }
  err = ledc_update_duty(LEDC_LOW_SPEED_MODE, config_.channel);
  if (err != ESP_OK) {
    return err;
  }
  pulse_us_ = us;
  return ESP_OK;
}

uint32_t PwmOut::DutyFor(uint32_t us) const
{
  const uint64_t full = 1ull << static_cast<unsigned>(config_.resolution);
  const uint64_t period = period_us();
  return static_cast<uint32_t>((static_cast<uint64_t>(us) * full + period / 2) / period);
}

}  // namespace rabcl_esp32
