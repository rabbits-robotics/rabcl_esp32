// 音の再生。タスクを 1 つ持ち、音声（1 回鳴らすファイル）と警告音（入っている間、繰り返す）を鳴らす
//
// 音声は、microSD の WAV（sound_format.hpp の形式）。Play で待ち行列に入れ、順に鳴らす。
// 警告音は、microSD の WAV を繰り返す。読めないときは、ブザー音で代わりに鳴らす。
// コーデックと microSD の初期化はタスクの中で行うので、Start() を呼んだ側は待たない。
#ifndef RABCL_ESP32__SOUND_PLAYER_HPP_
#define RABCL_ESP32__SOUND_PLAYER_HPP_

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>

#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "rabcl_esp32/audio_out.hpp"
#include "rabcl_esp32/beep.hpp"
#include "rabcl_esp32/sd_card.hpp"
#include "rabcl_esp32/sound_format.hpp"
#include "rabcl_esp32/wav_file.hpp"

namespace rabcl_esp32
{

constexpr size_t SOUND_QUEUE_DEPTH = 4;     // 待たせておける音声の数
constexpr size_t SOUND_PATH_MAX = 64;       // 音声のパスの長さの上限（終端を含む）
constexpr size_t SOUND_CHUNK_SAMPLES = 480;  // 1 回に書く量。10 ms

struct SoundStatus
{
  bool sd_mounted;
  bool codec_ok;
  bool warning_on;
  bool warning_from_file;      // false のときは、ブザー音で代わりに鳴らしている
  uint32_t files_played;       // 最後まで鳴らした数
  uint32_t files_failed;       // 開けない、形式が違う、途中で読めなくなった、コーデックが使えずに捨てた数
  uint32_t stack_free_bytes;   // 再生のタスクのスタックの、いままでの最小の空き。Start() の前は 0
};

struct SoundPlayerConfig
{
  AudioOutConfig audio;
  SdCardConfig sd;
  const char * sound_dir = nullptr;            // Play と warning_file のパスの起点。必ず指定する
  const char * warning_file = nullptr;        // 警告音のファイル。nullptr ならブザー音だけ
  WarningBeepConfig beep;
  // スピーカーのアンプの入り切り。切り替えられたら true を返す。空なら何もしない
  std::function<bool(bool on)> set_amp;
};

// コンストラクタはハードを触らない。Start() でタスクを作る
class SoundPlayer
{
public:
  explicit SoundPlayer(const SoundPlayerConfig & config);

  // タスクを作って、すぐ戻る。作れなければ ESP_ERR_NO_MEM、2 回目は ESP_ERR_INVALID_STATE
  esp_err_t Start();

  // sound_dir からの相対パスのファイルを 1 回鳴らす。再生中なら、そのあとに鳴らす。
  // 次のときは何もせずに false: Start() の前、パスが nullptr か空か長すぎる、
  // 同じパスが再生中か待っている、待ち行列がいっぱい。
  // タスクから呼ぶ。割り込みハンドラからは呼ばない
  bool Play(const char * path);

  // 入っている間、警告音を繰り返す。入れると、再生中の音声を止めて割り込む（止めた音声の続きは鳴らさない）
  void SetWarning(bool on);
  void SetVolume(int percent);  // 0〜100
  SoundStatus status() const;

private:
  static void TaskEntry(void * arg);
  void Run();
  void Wake();
  void ApplyVolume();
  void SetAmp(bool on);
  void WriteSilence(uint32_t ms);
  bool PopNext(char * path);
  void ClearCurrent();
  void DropPending();
  FILE * OpenPlayable(const char * path, WavInfo * info);
  void PlayFile(const char * path, bool stop_on_warning);
  void RunWarning();

  SoundPlayerConfig config_;
  AudioOut audio_;
  SdCard sd_;
  TaskHandle_t task_ = nullptr;

  // 待っている音声と、再生中の音声。mutex_ で守る
  SemaphoreHandle_t mutex_ = nullptr;
  char pending_[SOUND_QUEUE_DEPTH][SOUND_PATH_MAX] = {};
  size_t pending_head_ = 0;
  size_t pending_count_ = 0;
  char current_[SOUND_PATH_MAX] = {};

  std::atomic<bool> warning_{false};
  std::atomic<int> volume_request_{-1};  // -1 は要求なし

  std::atomic<bool> sd_mounted_{false};
  std::atomic<bool> codec_ok_{false};
  std::atomic<bool> warning_from_file_{false};
  std::atomic<uint32_t> files_played_{0};
  std::atomic<uint32_t> files_failed_{0};

  // タスクの中だけで使う
  bool amp_on_ = false;
  int16_t chunk_[SOUND_CHUNK_SAMPLES] = {};
};

}  // namespace rabcl_esp32

#endif  // RABCL_ESP32__SOUND_PLAYER_HPP_
