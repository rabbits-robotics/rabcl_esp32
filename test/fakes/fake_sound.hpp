// fake の内部状態（音のクラスが使うもの: 時計、I2C、I2S、コーデック、SPI / microSD、タスク、ミューテックス）。
// fake_state.hpp から読まれる。テストは fake_state.hpp を読めばよい
#ifndef FAKES__FAKE_SOUND_HPP_
#define FAKES__FAKE_SOUND_HPP_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_err.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

// TaskHandle_t の実体
struct FakeTask
{
  TaskFunction_t entry = nullptr;
  void * arg = nullptr;
  std::string name;
  uint32_t stack_bytes = 0;
  UBaseType_t priority = 0;
  uint32_t notifications = 0;  // xTaskNotifyGive で増え、ulTaskNotifyTake で 0 に戻る
};

// SemaphoreHandle_t の実体
struct FakeMutex
{
  bool taken = false;
};

namespace fake_state
{

void ResetSound();  // Reset() から呼ばれる

// --- 呼ばれた順 ---
// 初期化と片付けの主な呼び出しの名前が、呼ばれた順に入る（"i2s_new_channel"、"esp_codec_dev_open"、
// "spi_bus_initialize"、"esp_vfs_fat_sdspi_mount"、"esp_codec_dev_close"、"esp_codec_dev_delete"、
// "audio_codec_delete_xxx_if"、"i2s_channel_disable"、"i2s_del_channel"）。テストが自分の出来事を足してもよい
std::vector<std::string> & events();

// --- 時計 ---
int64_t & now_us();                   // esp_timer_get_time が返す値。vTaskDelay で 1 tick = 10 ms 進む
std::vector<TickType_t> & delays();   // vTaskDelay に渡された値の履歴

// --- I2C の応答の確認（i2c_master_probe）---
struct I2cProbe
{
  std::deque<esp_err_t> results;  // 先頭から順に返す。空になったら fallback
  esp_err_t fallback = ESP_OK;
  int calls = 0;
  int call_limit = 10000;         // 超えたら std::runtime_error（終わらないループを止める）
  i2c_master_bus_handle_t last_bus = nullptr;
  uint16_t last_addr = 0;
  int last_timeout_ms = 0;
};
I2cProbe & i2c_probe();

// --- I2S ---
struct I2s
{
  i2s_chan_config_t chan_config = {};
  i2s_std_config_t std_config = {};
  esp_err_t new_result = ESP_OK;
  esp_err_t init_result = ESP_OK;
  esp_err_t enable_result = ESP_OK;
  int new_calls = 0;
  int init_calls = 0;
  int enable_calls = 0;
  int disable_calls = 0;
  int del_calls = 0;
  int bad_deletes = 0;       // 作っていない、または消したあとのハンドルを消そうとした回数
  bool rx_requested = false;
  i2s_chan_handle_t last_tx = nullptr;  // 最後に作ったチャネル
  int alive = 0;             // 作って、まだ消していない数
};
I2s & i2s();

// --- コーデック（esp_codec_dev）---
struct Created
{
  bool fail = false;   // true なら、作成が nullptr を返す
  int created = 0;
  int deleted = 0;
  int bad_deletes = 0;  // 作っていない、または消したあとのものを消そうとした回数
};

struct Codec
{
  audio_codec_i2s_cfg_t i2s_cfg = {};
  audio_codec_i2c_cfg_t i2c_cfg = {};
  es8311_codec_cfg_t es8311_cfg = {};
  esp_codec_dev_cfg_t dev_cfg = {};
  esp_codec_dev_sample_info_t sample_info = {};

  Created data_if;
  Created ctrl_if;
  Created gpio_if;
  Created codec_if;
  Created dev;
  int open_result = ESP_CODEC_DEV_OK;
  int open_calls = 0;
  int close_calls = 0;

  std::vector<int16_t> written;      // 成功した書き込みのサンプル（累積）
  std::vector<size_t> write_sizes;   // 成功した書き込みごとのサンプル数
  size_t write_calls = 0;            // 書き込みの回数。失敗も数える
  size_t write_limit = 100000;       // 超えたら std::runtime_error（終わらないループを止める）
  std::function<void(size_t n)> on_write;     // n 回目（1 から）の書き込みの最初に呼ぶ
  std::function<bool(size_t n)> write_fails;  // true を返したら、n 回目の書き込みは失敗する

  std::vector<int> volumes;          // esp_codec_dev_set_out_vol に渡された値の履歴
  int volume_result = ESP_CODEC_DEV_OK;
};
Codec & codec();

// --- SPI のバスと microSD のマウント ---
struct Sd
{
  spi_bus_config_t bus_config = {};
  int bus_host = -1;
  int bus_dma = -1;
  int freed_host = -1;
  int bus_init_calls = 0;
  int bus_free_calls = 0;
  int mount_calls = 0;
  esp_err_t bus_init_result = ESP_OK;
  esp_err_t mount_result = ESP_OK;
  std::string mount_point;
  sdmmc_host_t host = {};
  sdspi_device_config_t device = {};
  esp_vfs_fat_mount_config_t mount_config = {};
};
Sd & sd();

// --- タスク ---
std::vector<std::unique_ptr<FakeTask>> & tasks();  // xTaskCreate で作られた順
BaseType_t & task_create_result();                 // xTaskCreate の戻り値（既定 pdPASS）
UBaseType_t & stack_high_water();                  // uxTaskGetStackHighWaterMark が返す値

// 通知が無いまま ulTaskNotifyTake に入ったときに呼ぶ。n は 1 から数えた回数。
// この中で通知を起こす操作（Play など）をすれば、タスクは続く。しなければ、タスクは眠る
std::function<void(int n)> & on_sleep();
int & sleeps();

// タスクが眠るところで、ulTaskNotifyTake が投げる
struct TaskSleeps
{
};

// 記録した関数を、いまのスレッドで呼ぶ。タスクが眠ったら true で戻る。関数が戻ってきたら false
bool RunTask(size_t index = 0);

// --- ミューテックス ---
bool & mutex_create_fails();  // true なら、xSemaphoreCreateMutex が nullptr を返す
int & mutexes_alive();        // 作って、まだ消していない数

}  // namespace fake_state

#endif  // FAKES__FAKE_SOUND_HPP_
