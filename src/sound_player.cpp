#include "rabcl_esp32/sound_player.hpp"

#include <algorithm>
#include <cstring>

#include <esp_log.h>

namespace rabcl_esp32
{

namespace
{

constexpr const char * TAG = "sound";

constexpr uint32_t SOUND_TASK_STACK = 8192;
constexpr UBaseType_t SOUND_TASK_PRIORITY = 1;  // アイドルの 1 つ上。制御を邪魔しない

// スピーカーのアンプを入れた直後と、切る直前に出す無音の長さ
constexpr uint32_t AMP_PAD_MS = 20;

// 音を止めるときに、音量を 0 まで下げる長さ。1 回に書く量と同じにしてある
constexpr uint32_t WARNING_FADE_MS = 10;
static_assert(
  SOUND_CHUNK_SAMPLES == AUDIO_SAMPLE_RATE_HZ * WARNING_FADE_MS / 1000,
  "fade length must be one chunk");

constexpr size_t FULL_PATH_MAX = 192;
constexpr size_t FILE_BUFFER_BYTES = 4096;  // microSD からまとめて読む量

// 繰り返して使う警告音のファイルの、長さの下限（100 ms）。これより短ければ、ブザー音にする
constexpr uint32_t WARNING_FILE_MIN_BYTES = AUDIO_SAMPLE_RATE_HZ / 10 * sizeof(int16_t);

// 警告音の途中でコーデックへ書けなくなったときに、やり直すまで待つ長さ。
// 待たずにやり直すと、書けない間、このタスクが眠らずに回り続ける
constexpr uint32_t WARNING_RETRY_WAIT_MS = 500;

// 音量を、先頭の 1 倍から末尾の 0 倍まで、まっすぐ下げる
void FadeOut(int16_t * samples, size_t count)
{
  for (size_t i = 0; i < count; ++i) {
    samples[i] = static_cast<int16_t>(static_cast<int32_t>(samples[i]) * static_cast<int32_t>(count - 1 - i) /
      static_cast<int32_t>(count));
  }
}

}  // namespace

SoundPlayer::SoundPlayer(const SoundPlayerConfig & config)
: config_(config), audio_(config.audio), sd_(config.sd)
{
}

esp_err_t SoundPlayer::Start()
{
  if (task_ != nullptr) {
    return ESP_ERR_INVALID_STATE;
  }
  mutex_ = xSemaphoreCreateMutex();
  if (mutex_ == nullptr) {
    return ESP_ERR_NO_MEM;
  }
  if (xTaskCreate(TaskEntry, "sound", SOUND_TASK_STACK, this, SOUND_TASK_PRIORITY, &task_) != pdPASS) {
    task_ = nullptr;
    vSemaphoreDelete(mutex_);
    mutex_ = nullptr;
    return ESP_ERR_NO_MEM;
  }
  return ESP_OK;
}

bool SoundPlayer::Play(const char * path)
{
  if (mutex_ == nullptr || path == nullptr) {
    return false;
  }
  const size_t length = strnlen(path, SOUND_PATH_MAX);
  if (length == 0 || length >= SOUND_PATH_MAX) {
    return false;
  }
  xSemaphoreTake(mutex_, portMAX_DELAY);
  // 同じ音声を積み上げない
  bool accepted = strcmp(current_, path) != 0 && pending_count_ < SOUND_QUEUE_DEPTH;
  for (size_t i = 0; accepted && i < pending_count_; ++i) {
    if (strcmp(pending_[(pending_head_ + i) % SOUND_QUEUE_DEPTH], path) == 0) {
      accepted = false;
    }
  }
  if (accepted) {
    memcpy(pending_[(pending_head_ + pending_count_) % SOUND_QUEUE_DEPTH], path, length + 1);
    ++pending_count_;
  }
  xSemaphoreGive(mutex_);
  if (accepted) {
    Wake();
  }
  return accepted;
}

void SoundPlayer::SetWarning(bool on)
{
  warning_ = on;
  Wake();
}

void SoundPlayer::SetVolume(int percent)
{
  volume_request_ = std::clamp(percent, 0, 100);
  Wake();
}

SoundStatus SoundPlayer::status() const
{
  SoundStatus status = {};
  status.sd_mounted = sd_mounted_;
  status.codec_ok = codec_ok_;
  status.warning_on = warning_;
  status.warning_from_file = warning_from_file_;
  status.files_played = files_played_;
  status.files_failed = files_failed_;
  status.stack_free_bytes = task_ != nullptr ? static_cast<uint32_t>(uxTaskGetStackHighWaterMark(task_)) : 0;
  return status;
}

void SoundPlayer::TaskEntry(void * arg)
{
  static_cast<SoundPlayer *>(arg)->Run();
}

void SoundPlayer::Run()
{
  // アンプを切った状態から始める。リセットの前に入っていたら、入ったまま残っていることがある。
  // コーデックを初期化するときの音を出さないよう、最初に切る
  if (config_.set_amp) {
    config_.set_amp(false);
  }

  // コーデック → microSD の順。どちらが失敗しても、タスクは動き続ける
  const esp_err_t audio_err = audio_.Start();
  codec_ok_ = audio_err == ESP_OK;
  if (audio_err != ESP_OK) {
    ESP_LOGW(TAG, "codec is not available: %s", esp_err_to_name(audio_err));
  }
  const esp_err_t sd_err = sd_.Start();
  sd_mounted_ = sd_err == ESP_OK;
  if (sd_err != ESP_OK) {
    ESP_LOGW(TAG, "microSD is not mounted: %s", esp_err_to_name(sd_err));
  }

  char path[SOUND_PATH_MAX];
  while (true) {
    ApplyVolume();
    if (!codec_ok_) {
      // 鳴らせないので、要求は受け取って捨てる
      DropPending();
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      continue;
    }
    if (warning_) {
      RunWarning();
      continue;
    }
    if (PopNext(path)) {
      PlayFile(path, true);
      ClearCurrent();
      continue;
    }
    SetAmp(false);
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  }
}

void SoundPlayer::Wake()
{
  if (task_ != nullptr) {
    xTaskNotifyGive(task_);
  }
}

void SoundPlayer::ApplyVolume()
{
  const int percent = volume_request_.exchange(-1);
  if (percent >= 0) {
    audio_.SetVolume(percent);
  }
}

void SoundPlayer::SetAmp(bool on)
{
  if (on == amp_on_) {
    return;
  }
  // 入り切りに失敗したら amp_on_ を変えない。次に呼ばれたときに、もう一度試す
  if (on) {
    const bool switched = !config_.set_amp || config_.set_amp(true);
    WriteSilence(AMP_PAD_MS);
    if (switched) {
      amp_on_ = true;
    }
  } else {
    // 送信バッファに残っている音が出終わってから、無音を AMP_PAD_MS 出して切る
    WriteSilence(AUDIO_BUFFER_MS + AMP_PAD_MS);
    if (!config_.set_amp || config_.set_amp(false)) {
      amp_on_ = false;
    }
  }
}

void SoundPlayer::WriteSilence(uint32_t ms)
{
  memset(chunk_, 0, sizeof(chunk_));
  size_t remaining = static_cast<size_t>(AUDIO_SAMPLE_RATE_HZ) * ms / 1000;
  while (remaining > 0) {
    const size_t count = std::min(remaining, SOUND_CHUNK_SAMPLES);
    if (audio_.Write(chunk_, count) != ESP_OK) {
      return;
    }
    remaining -= count;
  }
}

bool SoundPlayer::PopNext(char * path)
{
  xSemaphoreTake(mutex_, portMAX_DELAY);
  const bool found = pending_count_ > 0;
  if (found) {
    memcpy(path, pending_[pending_head_], SOUND_PATH_MAX);
    memcpy(current_, pending_[pending_head_], SOUND_PATH_MAX);
    pending_head_ = (pending_head_ + 1) % SOUND_QUEUE_DEPTH;
    --pending_count_;
  }
  xSemaphoreGive(mutex_);
  return found;
}

void SoundPlayer::ClearCurrent()
{
  xSemaphoreTake(mutex_, portMAX_DELAY);
  current_[0] = '\0';
  xSemaphoreGive(mutex_);
}

void SoundPlayer::DropPending()
{
  xSemaphoreTake(mutex_, portMAX_DELAY);
  files_failed_ += static_cast<uint32_t>(pending_count_);
  pending_count_ = 0;
  pending_head_ = 0;
  xSemaphoreGive(mutex_);
}

// sound_dir からの相対パスのファイルを開き、形式を確かめて、PCM の先頭まで進める。鳴らせなければ nullptr
FILE * SoundPlayer::OpenPlayable(const char * path, WavInfo * info)
{
  if (!sd_mounted_ || config_.sound_dir == nullptr) {
    return nullptr;
  }
  char full_path[FULL_PATH_MAX];
  const int length = snprintf(full_path, sizeof(full_path), "%s/%s", config_.sound_dir, path);
  if (length < 0 || static_cast<size_t>(length) >= sizeof(full_path)) {
    return nullptr;
  }
  FILE * file = fopen(full_path, "rb");
  if (file == nullptr) {
    ESP_LOGW(TAG, "cannot open: %s", path);
    return nullptr;
  }
  setvbuf(file, nullptr, _IOFBF, FILE_BUFFER_BYTES);
  if (!ParseWavHeader(file, info) || !IsPlayable(*info) ||
    fseek(file, static_cast<long>(info->data_offset), SEEK_SET) != 0)
  {
    ESP_LOGW(TAG, "not a %lu Hz / %u-bit / mono PCM WAV: %s", static_cast<unsigned long>(AUDIO_SAMPLE_RATE_HZ),
      static_cast<unsigned>(AUDIO_BITS_PER_SAMPLE), path);
    fclose(file);
    return nullptr;
  }
  return file;
}

// ファイルを 1 回鳴らす。stop_on_warning が真なら、警告が入ったところで、音量を下げて止める
void SoundPlayer::PlayFile(const char * path, bool stop_on_warning)
{
  WavInfo info = {};
  FILE * file = OpenPlayable(path, &info);
  if (file == nullptr) {
    if (!sd_mounted_) {
      ESP_LOGW(TAG, "microSD is not mounted, skipped: %s", path);
    }
    ++files_failed_;
    return;
  }
  SetAmp(true);

  uint32_t remaining = info.data_bytes;
  bool failed = false;
  bool stopped = false;
  while (remaining > 0) {
    const bool stop = stop_on_warning && warning_;
    const size_t want = std::min<size_t>(remaining, sizeof(chunk_));
    const size_t got = fread(chunk_, 1, want, file) & ~static_cast<size_t>(1);
    if (got == 0) {
      failed = true;  // 途中で読めなくなった（カードが抜けたなど）
      break;
    }
    const size_t count = got / sizeof(int16_t);
    if (stop) {
      FadeOut(chunk_, count);
    }
    if (audio_.Write(chunk_, count) != ESP_OK) {
      failed = true;
      break;
    }
    remaining -= static_cast<uint32_t>(got);
    if (stop) {
      stopped = true;
      break;
    }
    ApplyVolume();
  }
  fclose(file);

  if (failed) {
    ESP_LOGW(TAG, "stopped by an error: %s", path);
    ++files_failed_;
  } else if (!stopped) {
    ++files_played_;
  }
}

// 警告が入っている間、警告音を繰り返す。切られたら、音量を下げて止めて戻る
void SoundPlayer::RunWarning()
{
  WavInfo info = {};
  FILE * file = config_.warning_file != nullptr ? OpenPlayable(config_.warning_file, &info) : nullptr;
  if (file != nullptr && info.data_bytes < WARNING_FILE_MIN_BYTES) {
    // 短すぎるファイルを繰り返すと、読み直しばかりになって音が途切れる
    ESP_LOGW(TAG, "warning file is too short, using the beep");
    fclose(file);
    file = nullptr;
  }
  warning_from_file_ = file != nullptr;
  SetAmp(true);

  const uint32_t beep_period = WarningBeepPeriodSamples(config_.beep);
  uint32_t position = 0;  // 繰り返しの 1 回の中の位置。ファイルのときはバイト、ブザー音のときはサンプル
  uint32_t phase = 0;
  char path[SOUND_PATH_MAX];
  while (true) {
    size_t count = 0;
    bool boundary = false;  // 繰り返しの切れ目まで書いた
    if (file != nullptr) {
      const size_t want = std::min<size_t>(info.data_bytes - position, sizeof(chunk_));
      const size_t got = fread(chunk_, 1, want, file) & ~static_cast<size_t>(1);
      if (got > 0) {
        count = got / sizeof(int16_t);
        position += static_cast<uint32_t>(got);
        if (position >= info.data_bytes) {
          boundary = true;
          position = 0;
        }
      }
      if (got == 0 || (boundary && fseek(file, static_cast<long>(info.data_offset), SEEK_SET) != 0)) {
        // 読めなくなったら、ブザー音に切り替える
        ESP_LOGW(TAG, "warning file became unreadable, using the beep");
        fclose(file);
        file = nullptr;
        warning_from_file_ = false;
        position = 0;
        phase = 0;
        if (got == 0) {
          continue;
        }
      }
    } else {
      count = std::min<size_t>(beep_period - position, SOUND_CHUNK_SAMPLES);
      FillWarningBeep(chunk_, count, position, &phase, config_.beep);
      position += static_cast<uint32_t>(count);
      if (position >= beep_period) {
        boundary = true;
        position = 0;
      }
    }

    const bool stop = !warning_;
    if (stop) {
      FadeOut(chunk_, count);
    }
    if (audio_.Write(chunk_, count) != ESP_OK) {
      if (stop) {
        // 警告は切られている。音量を下げるチャンクが書けなかっただけなので、そのまま抜ける
        ESP_LOGW(TAG, "audio write failed while the warning is being stopped");
        break;
      }
      // 警告が入ったままなので、呼んだ側がもう一度ここへ入ってくる。その前に待つ
      ESP_LOGW(TAG, "audio write failed while the warning is on. retrying in %lu ms",
        static_cast<unsigned long>(WARNING_RETRY_WAIT_MS));
      vTaskDelay(pdMS_TO_TICKS(WARNING_RETRY_WAIT_MS));
      break;
    }
    if (stop) {
      break;
    }
    ApplyVolume();

    // 切れ目ごとに、待っている音声を 1 つ鳴らしてから、警告音に戻る
    if (boundary && PopNext(path)) {
      PlayFile(path, false);
      ClearCurrent();
      if (!warning_) {
        break;  // 音声の間に警告が切られた。警告音の頭を鳴らさずに抜ける
      }
    }
  }
  if (file != nullptr) {
    fclose(file);
  }
  warning_from_file_ = false;
}

}  // namespace rabcl_esp32
