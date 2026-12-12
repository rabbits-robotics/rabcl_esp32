#include "fake_sound.hpp"

#include <algorithm>
#include <cstring>
#include <set>
#include <stdexcept>

#include "esp_timer.h"

namespace
{

// 作ったものの置き場。消したら外す。外にあるものを消そうとしたら、数える
template<typename T>
class Pool
{
public:
  T * Make()
  {
    T * item = new T();
    alive_.insert(item);
    return item;
  }
  bool Delete(const T * item)
  {
    T * key = const_cast<T *>(item);
    if (alive_.erase(key) == 0) {
      return false;
    }
    delete key;
    return true;
  }
  void Clear()
  {
    for (T * item : alive_) {
      delete item;
    }
    alive_.clear();
  }
  size_t size() const {return alive_.size();}

private:
  std::set<T *> alive_;
};

Pool<i2s_channel_obj_t> & channels()
{
  static Pool<i2s_channel_obj_t> pool;
  return pool;
}

Pool<audio_codec_data_if_t> & data_ifs()
{
  static Pool<audio_codec_data_if_t> pool;
  return pool;
}

Pool<audio_codec_ctrl_if_t> & ctrl_ifs()
{
  static Pool<audio_codec_ctrl_if_t> pool;
  return pool;
}

Pool<audio_codec_gpio_if_t> & gpio_ifs()
{
  static Pool<audio_codec_gpio_if_t> pool;
  return pool;
}

Pool<audio_codec_if_t> & codec_ifs()
{
  static Pool<audio_codec_if_t> pool;
  return pool;
}

// esp_codec_dev_handle_t の実体
struct FakeCodecDev
{
  bool open = false;
};

Pool<FakeCodecDev> & devs()
{
  static Pool<FakeCodecDev> pool;
  return pool;
}

Pool<FakeMutex> & mutexes()
{
  static Pool<FakeMutex> pool;
  return pool;
}

FakeTask * & current_task()
{
  static FakeTask * task = nullptr;
  return task;
}

template<typename T>
const T * MakeCounted(fake_state::Created & record, Pool<T> & pool)
{
  if (record.fail) {
    return nullptr;
  }
  ++record.created;
  return pool.Make();
}

template<typename T>
int DeleteCounted(fake_state::Created & record, Pool<T> & pool, const T * item)
{
  if (!pool.Delete(item)) {
    ++record.bad_deletes;
    return ESP_CODEC_DEV_DRV_ERR;
  }
  ++record.deleted;
  return ESP_CODEC_DEV_OK;
}

}  // namespace

namespace fake_state
{

std::vector<std::string> & events()
{
  static std::vector<std::string> list;
  return list;
}

int64_t & now_us()
{
  static int64_t now = 0;
  return now;
}

std::vector<TickType_t> & delays()
{
  static std::vector<TickType_t> list;
  return list;
}

I2cProbe & i2c_probe()
{
  static I2cProbe record;
  return record;
}

I2s & i2s()
{
  static I2s record;
  return record;
}

Codec & codec()
{
  static Codec record;
  return record;
}

Sd & sd()
{
  static Sd record;
  return record;
}

std::vector<std::unique_ptr<FakeTask>> & tasks()
{
  static std::vector<std::unique_ptr<FakeTask>> list;
  return list;
}

BaseType_t & task_create_result()
{
  static BaseType_t result = pdPASS;
  return result;
}

UBaseType_t & stack_high_water()
{
  static UBaseType_t value = 0;
  return value;
}

std::function<void(int n)> & on_sleep()
{
  static std::function<void(int n)> hook;
  return hook;
}

int & sleeps()
{
  static int count = 0;
  return count;
}

bool RunTask(size_t index)
{
  FakeTask * task = tasks().at(index).get();
  current_task() = task;
  bool slept = false;
  try {
    task->entry(task->arg);
  } catch (const TaskSleeps &) {
    slept = true;
  } catch (...) {
    current_task() = nullptr;
    throw;
  }
  current_task() = nullptr;
  return slept;
}

bool & mutex_create_fails()
{
  static bool fails = false;
  return fails;
}

int & mutexes_alive()
{
  static int count = 0;
  return count;
}

void ResetSound()
{
  events().clear();
  now_us() = 0;
  delays().clear();
  i2c_probe() = I2cProbe();
  i2s() = I2s();
  codec() = Codec();
  sd() = Sd();
  tasks().clear();
  task_create_result() = pdPASS;
  stack_high_water() = 0;
  on_sleep() = nullptr;
  sleeps() = 0;
  mutex_create_fails() = false;
  mutexes_alive() = 0;
  current_task() = nullptr;
  channels().Clear();
  data_ifs().Clear();
  ctrl_ifs().Clear();
  gpio_ifs().Clear();
  codec_ifs().Clear();
  devs().Clear();
  mutexes().Clear();
}

}  // namespace fake_state

// --- esp_timer / FreeRTOS のタスク ---

int64_t esp_timer_get_time(void)
{
  return fake_state::now_us();
}

void vTaskDelay(TickType_t ticks)
{
  fake_state::delays().push_back(ticks);
  fake_state::now_us() += static_cast<int64_t>(ticks) * (1000000 / configTICK_RATE_HZ);
}

BaseType_t xTaskCreate(
  TaskFunction_t entry, const char * name, uint32_t stack_bytes, void * arg, UBaseType_t priority,
  TaskHandle_t * handle)
{
  if (fake_state::task_create_result() != pdPASS) {
    return fake_state::task_create_result();
  }
  auto task = std::make_unique<FakeTask>();
  task->entry = entry;
  task->arg = arg;
  task->name = name != nullptr ? name : "";
  task->stack_bytes = stack_bytes;
  task->priority = priority;
  if (handle != nullptr) {
    *handle = task.get();
  }
  fake_state::tasks().push_back(std::move(task));
  return pdPASS;
}

BaseType_t xTaskNotifyGive(TaskHandle_t task)
{
  ++task->notifications;
  return pdPASS;
}

uint32_t ulTaskNotifyTake(BaseType_t clear_on_exit, TickType_t)
{
  FakeTask * task = current_task();
  if (task == nullptr) {
    throw std::logic_error("ulTaskNotifyTake was called outside fake_state::RunTask");
  }
  if (task->notifications == 0) {
    const int n = ++fake_state::sleeps();
    if (fake_state::on_sleep()) {
      fake_state::on_sleep()(n);
    }
    if (task->notifications == 0) {
      throw fake_state::TaskSleeps();
    }
  }
  const uint32_t count = task->notifications;
  task->notifications = clear_on_exit != pdFALSE ? 0 : count - 1;
  return count;
}

UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t)
{
  return fake_state::stack_high_water();
}

// --- ミューテックス ---

SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
  if (fake_state::mutex_create_fails()) {
    return nullptr;
  }
  ++fake_state::mutexes_alive();
  return mutexes().Make();
}

void vSemaphoreDelete(SemaphoreHandle_t mutex)
{
  if (!mutexes().Delete(mutex)) {
    throw std::logic_error("vSemaphoreDelete: not a live mutex");
  }
  --fake_state::mutexes_alive();
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t)
{
  if (mutex->taken) {
    throw std::logic_error("xSemaphoreTake: the mutex is already taken (deadlock)");
  }
  mutex->taken = true;
  return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex)
{
  if (!mutex->taken) {
    throw std::logic_error("xSemaphoreGive: the mutex is not taken");
  }
  mutex->taken = false;
  return pdTRUE;
}

// --- I2C ---

esp_err_t i2c_master_probe(i2c_master_bus_handle_t bus, uint16_t address, int xfer_timeout_ms)
{
  auto & record = fake_state::i2c_probe();
  if (++record.calls > record.call_limit) {
    throw std::runtime_error("i2c_master_probe: call limit exceeded");
  }
  record.last_bus = bus;
  record.last_addr = address;
  record.last_timeout_ms = xfer_timeout_ms;
  if (record.results.empty()) {
    return record.fallback;
  }
  const esp_err_t result = record.results.front();
  record.results.pop_front();
  return result;
}

// --- I2S ---

esp_err_t i2s_new_channel(const i2s_chan_config_t * config, i2s_chan_handle_t * tx, i2s_chan_handle_t * rx)
{
  auto & record = fake_state::i2s();
  ++record.new_calls;
  fake_state::events().push_back("i2s_new_channel");
  record.chan_config = *config;
  record.rx_requested = rx != nullptr;
  if (record.new_result != ESP_OK) {
    return record.new_result;
  }
  if (tx != nullptr) {
    *tx = channels().Make();
    record.last_tx = *tx;
    ++record.alive;
  }
  return ESP_OK;
}

esp_err_t i2s_channel_init_std_mode(i2s_chan_handle_t, const i2s_std_config_t * config)
{
  auto & record = fake_state::i2s();
  ++record.init_calls;
  record.std_config = *config;
  return record.init_result;
}

esp_err_t i2s_channel_enable(i2s_chan_handle_t handle)
{
  auto & record = fake_state::i2s();
  ++record.enable_calls;
  if (record.enable_result == ESP_OK) {
    handle->enabled = true;
  }
  return record.enable_result;
}

esp_err_t i2s_channel_disable(i2s_chan_handle_t handle)
{
  ++fake_state::i2s().disable_calls;
  fake_state::events().push_back("i2s_channel_disable");
  if (!handle->enabled) {
    return ESP_ERR_INVALID_STATE;  // 本物と同じ。止まっているチャネルを止めるとエラー
  }
  handle->enabled = false;
  return ESP_OK;
}

esp_err_t i2s_del_channel(i2s_chan_handle_t handle)
{
  auto & record = fake_state::i2s();
  ++record.del_calls;
  fake_state::events().push_back("i2s_del_channel");
  if (handle != nullptr && handle->enabled) {
    // 本物と同じ。有効なままのチャネルは消せない
    ++record.bad_deletes;
    return ESP_ERR_INVALID_STATE;
  }
  if (!channels().Delete(handle)) {
    ++record.bad_deletes;
    return ESP_ERR_INVALID_ARG;
  }
  --record.alive;
  return ESP_OK;
}

// --- コーデック ---

const audio_codec_gpio_if_t * audio_codec_new_gpio(void)
{
  return MakeCounted(fake_state::codec().gpio_if, gpio_ifs());
}

const audio_codec_ctrl_if_t * audio_codec_new_i2c_ctrl(audio_codec_i2c_cfg_t * config)
{
  fake_state::codec().i2c_cfg = *config;
  return MakeCounted(fake_state::codec().ctrl_if, ctrl_ifs());
}

const audio_codec_data_if_t * audio_codec_new_i2s_data(audio_codec_i2s_cfg_t * config)
{
  fake_state::codec().i2s_cfg = *config;
  return MakeCounted(fake_state::codec().data_if, data_ifs());
}

const audio_codec_if_t * es8311_codec_new(es8311_codec_cfg_t * config)
{
  fake_state::codec().es8311_cfg = *config;
  return MakeCounted(fake_state::codec().codec_if, codec_ifs());
}

int audio_codec_delete_codec_if(const audio_codec_if_t * codec_if)
{
  fake_state::events().push_back("audio_codec_delete_codec_if");
  return DeleteCounted(fake_state::codec().codec_if, codec_ifs(), codec_if);
}

int audio_codec_delete_ctrl_if(const audio_codec_ctrl_if_t * ctrl_if)
{
  fake_state::events().push_back("audio_codec_delete_ctrl_if");
  return DeleteCounted(fake_state::codec().ctrl_if, ctrl_ifs(), ctrl_if);
}

int audio_codec_delete_gpio_if(const audio_codec_gpio_if_t * gpio_if)
{
  fake_state::events().push_back("audio_codec_delete_gpio_if");
  return DeleteCounted(fake_state::codec().gpio_if, gpio_ifs(), gpio_if);
}

int audio_codec_delete_data_if(const audio_codec_data_if_t * data_if)
{
  fake_state::events().push_back("audio_codec_delete_data_if");
  return DeleteCounted(fake_state::codec().data_if, data_ifs(), data_if);
}

esp_codec_dev_handle_t esp_codec_dev_new(esp_codec_dev_cfg_t * config)
{
  auto & record = fake_state::codec();
  record.dev_cfg = *config;
  if (record.dev.fail) {
    return nullptr;
  }
  ++record.dev.created;
  return devs().Make();
}

int esp_codec_dev_open(esp_codec_dev_handle_t codec, esp_codec_dev_sample_info_t * sample_info)
{
  auto & record = fake_state::codec();
  ++record.open_calls;
  fake_state::events().push_back("esp_codec_dev_open");
  record.sample_info = *sample_info;
  if (record.open_result == ESP_CODEC_DEV_OK) {
    static_cast<FakeCodecDev *>(codec)->open = true;
  }
  return record.open_result;
}

int esp_codec_dev_write(esp_codec_dev_handle_t, void * data, int len)
{
  auto & record = fake_state::codec();
  const size_t n = ++record.write_calls;
  if (n > record.write_limit) {
    throw std::runtime_error("esp_codec_dev_write: write limit exceeded (a loop that never ends?)");
  }
  if (record.on_write) {
    record.on_write(n);
  }
  if (record.write_fails && record.write_fails(n)) {
    return ESP_CODEC_DEV_WRITE_FAIL;
  }
  const size_t count = static_cast<size_t>(len) / sizeof(int16_t);
  const size_t before = record.written.size();
  record.written.resize(before + count);
  memcpy(record.written.data() + before, data, count * sizeof(int16_t));
  record.write_sizes.push_back(count);
  return ESP_CODEC_DEV_OK;
}

int esp_codec_dev_set_out_vol(esp_codec_dev_handle_t, int volume)
{
  auto & record = fake_state::codec();
  record.volumes.push_back(volume);
  return record.volume_result;
}

int esp_codec_dev_close(esp_codec_dev_handle_t codec)
{
  fake_state::events().push_back("esp_codec_dev_close");
  ++fake_state::codec().close_calls;
  static_cast<FakeCodecDev *>(codec)->open = false;
  return ESP_CODEC_DEV_OK;
}

void esp_codec_dev_delete(esp_codec_dev_handle_t codec)
{
  fake_state::events().push_back("esp_codec_dev_delete");
  auto & record = fake_state::codec().dev;
  if (!devs().Delete(static_cast<FakeCodecDev *>(codec))) {
    ++record.bad_deletes;
    return;
  }
  ++record.deleted;
}

// --- SPI / microSD ---

esp_err_t spi_bus_initialize(spi_host_device_t host, const spi_bus_config_t * config, spi_dma_chan_t dma)
{
  auto & record = fake_state::sd();
  ++record.bus_init_calls;
  fake_state::events().push_back("spi_bus_initialize");
  record.bus_host = static_cast<int>(host);
  record.bus_config = *config;
  record.bus_dma = static_cast<int>(dma);
  return record.bus_init_result;
}

esp_err_t spi_bus_free(spi_host_device_t host)
{
  auto & record = fake_state::sd();
  ++record.bus_free_calls;
  record.freed_host = static_cast<int>(host);
  return ESP_OK;
}

esp_err_t esp_vfs_fat_sdspi_mount(
  const char * base_path, const sdmmc_host_t * host, const sdspi_device_config_t * device,
  const esp_vfs_fat_mount_config_t * mount_config, sdmmc_card_t ** card)
{
  static sdmmc_card_t fake_card = {};
  auto & record = fake_state::sd();
  ++record.mount_calls;
  fake_state::events().push_back("esp_vfs_fat_sdspi_mount");
  record.mount_point = base_path != nullptr ? base_path : "";
  record.host = *host;
  record.device = *device;
  record.mount_config = *mount_config;
  if (record.mount_result != ESP_OK) {
    return record.mount_result;
  }
  if (card != nullptr) {
    *card = &fake_card;
  }
  return ESP_OK;
}
