# 音のクラスを rabcl_esp32 へ入れる 実装計画

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** gamma_turret_p4x_fw の音のクラスを、単体テストを付けて rabcl_esp32 へ移し、ファームウェアをライブラリのものに切り替える。

**Architecture:** 6 つのヘッダと 5 つの `.cpp` を `namespace rabcl_esp32` に入れて移す。ESP-IDF / FreeRTOS / `esp_codec_dev` は `test/fakes/` の偽ヘッダに差し替え、`SoundPlayer` のタスクはテストのスレッドでそのまま呼ぶ。`esp_codec_dev` への依存は、ライブラリの `idf_component.yml` に書く。

**Tech Stack:** C++17、ESP-IDF 5.5.5（pioarduino 55.03.312）、`esp_codec_dev` ^1.5.10、googletest 1.15.2、PlatformIO Core 6.2.0

**Spec:** [../specs/2026-12-12-sound-classes-design.md](../specs/2026-12-12-sound-classes-design.md)

## Global Constraints

- 動きは変えない。変えるのは、設計書の「移すときに変えること」の表にあるものだけ
- ライブラリに、基板や機体に固有の値（ピン、I2C のアドレス、ファイル名、フォルダ名）を入れない。音のファイルをリポジトリに入れない（テストの WAV はテストの中で作る）
- 名前は `namespace rabcl_esp32`。インクルードガードは `RABCL_ESP32__XXX_HPP_`。ライブラリの中のインクルードは `"rabcl_esp32/xxx.hpp"`。名前空間の別名は使わない
- 定数は `UPPER_SNAKE_CASE`、関数は `PascalCase`、メンバは末尾に `_`。関数とクラスの `{` は次の行、`Type & name`、インデント 2
- テストは Linux（CI）と Windows（MinGW）の両方で通ること。`-Wall -Wextra -Wpedantic` で警告を出さない
- `pio run` は PowerShell から、1 つずつ
- コミットと push は、ユーザーの承認と指示があってから。コミットの前に、ステージした差分の個人情報の検査をする。メッセージは 1 行
- ライブラリのテストの回し方（Windows）: PlatformIO に付いてくる cmake / ninja と、PC の g++（MinGW）

## Review Focus

1. 警告音の途中でコーデックへの書き込みが失敗し続ける → タスクが眠らずに回らないこと（Task 4 の `WarningWaitsBeforeRetryingAFailedWrite`）
2. 音声の再生中に同じパスを `Play` する → 積み上がらないこと（Task 4 の `PlayRejectsThePathBeingPlayed`）
3. 初期化の途中で失敗 → I2S のチャネルやコーデックの口が残らず、2 重に消さないこと（Task 2 の `StartFailureAt*ReleasesEverythingOnce`）
4. 壊れた WAV（チャンクの大きさがファイルより大きい、`data` が無い）→ 読み続けず false を返すこと（Task 1）
5. microSD が無い状態で警告を入れる → ブザー音で鳴ること（Task 4 の `WarningUsesTheBeepWithoutSdCard`）

---

### Task 1: `sound_format` / `wav_file` / `beep`

**Files:**
- Create: `include/rabcl_esp32/sound_format.hpp`、`wav_file.hpp`、`beep.hpp`、`src/wav_file.cpp`、`src/beep.cpp`（gamma_turret_p4x_fw の `src/` の同名のファイルから）
- Create: `test/test_wav_file.cpp`、`test/test_beep.cpp`、`test/wav_builder.hpp`（テスト用。WAV のバイト列とファイルを作る）
- Modify: `test/CMakeLists.txt`

**Interfaces:**
- Produces（すべて `rabcl_esp32::`）: `AUDIO_SAMPLE_RATE_HZ`（48000）、`AUDIO_BITS_PER_SAMPLE`（16）、`AUDIO_CHANNELS`（1）、`struct WavInfo`、`bool ParseWavHeader(FILE *, WavInfo *)`、`bool IsPlayable(const WavInfo &)`、`BEEP_RAMP_MS`（5）、`struct WarningBeepConfig`、`uint32_t WarningBeepPeriodSamples(const WarningBeepConfig &)`、`void FillTone(int16_t *, size_t, uint32_t, int16_t, uint32_t *)`、`void FillWarningBeep(int16_t *, size_t, uint32_t, uint32_t *, const WarningBeepConfig &)`
- Produces（テスト用、`wav_builder.hpp`）: `std::vector<uint8_t> MakeWav(const WavSpec & spec, const std::vector<int16_t> & samples)`（`WavSpec` は format / channels / sample_rate / bits、`fmt` の前後に挟むチャンク）、`void WriteFile(const std::filesystem::path &, const std::vector<uint8_t> &)`、`FILE * OpenBytes(const std::vector<uint8_t> &)`（一時ファイルに書いて `rb` で開く）

- [ ] **Step 1: テストを書く**（ヘッダはまだ無い）
  - `WavFile.ParsesAMinimalHeader`: 44 バイトのヘッダ + 100 サンプル → format 1、channels 1、48000、16、`data_offset == 44`、`data_bytes == 200`
  - `WavFile.SkipsUnknownChunks`: `fmt` と `data` の間に `LIST`（10 バイト）→ `data_offset == 62`
  - `WavFile.SkipsThePadByteOfAnOddSizedChunk`: `LIST` が 9 バイト + 詰め物 1 → `data_offset == 62`
  - `WavFile.RejectsDataBeforeFmt` / `RejectsAShortFmtChunk`（14 バイト）/ `RejectsNonRiff` / `RejectsNonWave` / `RejectsATruncatedHeader`（11 バイト、20 バイト）/ `RejectsAChunkLargerThanTheFile` / `RejectsAFileWithoutData` / `RejectsNullArguments`
  - `WavFile.StopsAfter64Chunks`: 空の `JUNK` を 64 個並べてから `fmt` と `data` → false
  - `WavFile.ClampsDataBytesToTheRestOfTheFile`: `data` の大きさ 1000、実際は 200 → `data_bytes == 200`
  - `WavFile.DropsAnOddTrailingByte`: `data` が 201 バイト → `data_bytes == 200`
  - `WavFile.IsPlayableChecksEveryField`: format 3、channels 2、44100、8 ビット、`data_bytes == 1` はどれも false、既定は true
  - `Beep.PeriodSamples`: 500 ms → 24000、0 ms → 1
  - `Beep.FillToneHasTheRequestedFrequencyAndAmplitude`: 1000 Hz、振幅 10000、48000 サンプル → 上向きのゼロ交差が 1000 ± 1、最大が 9990〜10000、最小が −10000〜−9990
  - `Beep.FillToneContinuesThePhaseAcrossCalls`: 100 + 100 サンプルに分けたものが、200 サンプルを 1 回で作ったものと一致
  - `Beep.WarningBeepStartsAndEndsAtZero`: 既定の設定 → `out[0] == 0`、位置 7199（150 ms の最後）の絶対値が 100 未満
  - `Beep.WarningBeepRampsOver5Ms`: 先頭の 240 サンプルの包絡（24 サンプルごとの絶対値の最大）が単調に増え、位置 240〜6959 の最大が 15990 以上
  - `Beep.WarningBeepIsSilentAfterOnMs`: 位置 7200〜23999 が全部 0
  - `Beep.WarningBeepWrapsAtThePeriod`: 位置 23990 から 20 サンプル → 先頭の 10 が 0、あとの 10 が位置 0 からの 10 サンプルと一致
  - `Beep.WarningBeepInChunksEqualsOneShot`: 480 ずつ 100 回と、48000 を 1 回が一致
  - `Beep.WarningBeepClampsOnMsToThePeriod`: `on_ms` 800、`period_ms` 500 → 1 周期の中に無音の区間が無い（両端の傾きを除く）
- [ ] **Step 2: ビルドして、ヘッダが無くて失敗するのを見る**
- [ ] **Step 3: ファイルを移す**（名前空間、ガード、インクルード）
- [ ] **Step 4: テストが全部通るのを見る**
- [ ] **Step 5: 壊して確かめる**（1 つずつ。落ちるのを見たら戻す）
  - `wav_file.cpp` の `+ (size & 1U)` を消す → `SkipsThePadByteOfAnOddSizedChunk` が落ちる
  - `if (bytes > file_size - pos)` の切り詰めを消す → `ClampsDataBytesToTheRestOfTheFile` が落ちる
  - `beep.cpp` の `gain` をいつも 1.0 にする → `WarningBeepRampsOver5Ms` が落ちる
  - `if (pos >= period) pos = 0;` を消す → `WarningBeepWrapsAtThePeriod` が落ちる

### Task 2: `AudioOut`

**Files:**
- Create: `include/rabcl_esp32/audio_out.hpp`、`src/audio_out.cpp`、`test/test_audio_out.cpp`
- Create: `test/fakes/driver/i2c_master.h`、`driver/i2s_types.h`、`driver/i2s_std.h`、`esp_codec_dev.h`、`esp_codec_dev_defaults.h`、`esp_timer.h`、`freertos/task.h`
- Modify: `test/fakes/fake_state.hpp` / `.cpp`、`test/fakes/esp_err.h`（`ESP_ERR_NOT_FOUND` 0x105 を足す）、`test/CMakeLists.txt`

**Interfaces:**
- Produces: `rabcl_esp32::AUDIO_BUFFER_MS`（22）、`struct AudioOutConfig`、`class AudioOut`（`Start()` / `Write(const int16_t *, size_t)` / `SetVolume(int)` / `ok()`）。中身はいまと同じ
- Produces（`fake_state::`）:
  - `int64_t & now_us()`（`esp_timer_get_time` が返す。`vTaskDelay(ticks)` で `ticks × 10000` 進む）、`std::vector<TickType_t> & delays()`
  - `I2cProbe & i2c_probe()`: `std::deque<esp_err_t> results`（空になったら `fallback`）、`esp_err_t fallback`、`int calls`、`uint16_t last_addr`、`int last_timeout_ms`
  - `I2s & i2s()`: `i2s_chan_config_t chan_config`、`i2s_std_config_t std_config`、`esp_err_t new_result / init_result / enable_result`、`int new_calls / init_calls / enable_calls / disable_calls / del_calls`、`bool rx_requested`
  - `Codec & codec()`: 渡された設定（`i2s_cfg` / `i2c_cfg` / `es8311_cfg` / `dev_cfg` / `sample_info`）、作成の失敗（`bool fail_data_if / fail_ctrl_if / fail_gpio_if / fail_codec_if / fail_dev`、`int open_result`）、作った数と消した数（`data_if` / `ctrl_if` / `gpio_if` / `codec_if` / `dev` ごとに `created` と `deleted`、`open_calls`、`close_calls`）、`std::vector<int16_t> written`、`std::vector<size_t> write_sizes`（成功した書き込みごとのサンプル数）、`size_t write_calls`（失敗も数える）、`std::function<void(size_t n)> on_write`（n は 1 から。記録の前に呼ぶ）、`std::function<bool(size_t n)> write_fails`、`size_t write_limit`（既定 100000。超えたら `std::runtime_error`）、`std::vector<int> volumes`、`int volume_result`
  - `Reset()` が上の全部を初期値に戻す

- [ ] **Step 1: テストを書く**
  - `AudioOut.StartRequiresAnI2cBus`: `i2c_bus == nullptr` → `ESP_ERR_INVALID_ARG`、I2S を作らない
  - `AudioOut.StartWaitsUntilTheCodecAnswers`: probe が 3 回失敗してから成功 → `ESP_OK`、`delays()` は 1 tick が 3 回、probe の `last_addr == 0x18`、`last_timeout_ms == 20`
  - `AudioOut.StartGivesUpAfterOneSecond`: probe がいつも失敗 → `ESP_ERR_NOT_FOUND`、`now_us() >= 1000000`、I2S を作らない
  - `AudioOut.StartConfiguresI2s`: ポート、マスター、`dma_desc_num == 4`、`dma_frame_num == 256`、`auto_clear`、受信側を作らない、ピン（mclk / bclk / ws / dout が設定のとおり、din は未使用）、48000 Hz、16 ビット、モノラル、`enable_calls == 1`
  - `AudioOut.StartConfiguresTheCodec`: `i2c_cfg.addr == 0x30`（0x18 を 1 ビットずらす）、`bus_handle`、`i2s_cfg.tx_handle` が作ったチャネル、DAC、`pa_pin == -1`、`use_mclk`、`dev_type` が出力、`sample_info` が 16 / 1 / 48000
  - `AudioOut.StartAppliesTheInitialVolume`: `volume_percent` 35 → `volumes == {35}`
  - `AudioOut.StartFailureAtNewChannelReleasesEverythingOnce` / `AtInitStdMode` / `AtEnable` / `AtDataIf` / `AtCtrlIf` / `AtGpioIf` / `AtCodecIf` / `AtDevNew` / `AtDevOpen`: エラーを返し、`ok() == false`、作ったものは `created == deleted`、チャネルは作っていれば `del_calls == 1`、作っていなければ 0
  - `AudioOut.SecondStartIsRejected`: `ESP_ERR_INVALID_STATE`、`new_calls == 1`
  - `AudioOut.StartCanBeRetriedAfterAFailure`: 1 回目は probe 失敗、2 回目は成功 → `ESP_OK`
  - `AudioOut.WriteBeforeStartIsRejected` / `SetVolumeBeforeStartIsRejected`: `ESP_ERR_INVALID_STATE`
  - `AudioOut.WritePassesSamplesToTheCodec`: 3 サンプル → `written` が一致、バイト数 6
  - `AudioOut.WriteOfZeroSamplesDoesNothing`: `write_calls == 0`、`ESP_OK`
  - `AudioOut.WriteReportsFailure`: `write_fails` → `ESP_FAIL`
  - `AudioOut.SetVolumeClampsToZeroToHundred`: −5、50、130 → `volumes` の末尾が 0、50、100
- [ ] **Step 2: ビルドが失敗するのを見る** → **Step 3: 偽ヘッダと `fake_state` を足し、ファイルを移す** → **Step 4: 全部通るのを見る**
- [ ] **Step 5: 壊して確かめる**
  - `Cleanup()` の `i2s_del_channel` を消す → `StartFailureAtDataIf...` などが落ちる
  - `config_.i2c_addr << 1` の `<< 1` を消す → `StartConfiguresTheCodec` が落ちる
  - `CODEC_RETRY_LIMIT_US` の打ち切りを消す → `StartGivesUpAfterOneSecond` が上限で落ちる（偽の probe に呼び出しの上限 10000 を入れておく）

### Task 3: `SdCard`

**Files:**
- Create: `include/rabcl_esp32/sd_card.hpp`、`src/sd_card.cpp`、`test/test_sd_card.cpp`
- Create: `test/fakes/driver/spi_common.h`、`driver/sdspi_host.h`、`hal/spi_types.h`、`sd_protocol_types.h`、`sdmmc_cmd.h`、`esp_vfs_fat.h`
- Modify: `test/fakes/fake_state.hpp` / `.cpp`、`test/CMakeLists.txt`

**Interfaces:**
- Produces: `struct rabcl_esp32::SdCardConfig`、`class rabcl_esp32::SdCard`（`Start()` / `mounted()`）
- Produces（`fake_state::`）: `Sd & sd()`: `spi_bus_config_t bus_config`、`int bus_host`、`int bus_init_calls / bus_free_calls / mount_calls`、`esp_err_t bus_init_result / mount_result`、`std::string mount_point`、`sdmmc_host_t host`、`sdspi_device_config_t device`、`esp_vfs_fat_sdmmc_mount_config_t mount_config`

- [ ] **Step 1: テストを書く**
  - `SdCard.StartConfiguresTheBusAndMounts`: ピン（mosi / miso / clk、quadwp と quadhd は未使用）、`max_transfer_sz == 2048`、ホスト、`host.slot`、`host.max_freq_khz`、`device.gpio_cs`、`device.host_id`、`mount_point`、`format_if_mount_failed == false`、`max_files == 4`、`mounted() == true`
  - `SdCard.BusFailureSkipsTheMount`: `bus_init_result = ESP_ERR_INVALID_STATE` → その値を返す、`mount_calls == 0`、`bus_free_calls == 0`
  - `SdCard.MountFailureFreesTheBus`: `mount_result = ESP_ERR_TIMEOUT` → その値を返す、`bus_free_calls == 1`、`mounted() == false`
  - `SdCard.SecondStartIsRejected`: `ESP_ERR_INVALID_STATE`、`bus_init_calls == 1`
  - `SdCard.StartCanBeRetriedAfterAFailure`
- [ ] **Step 2〜4: 失敗を見る → 移す → 通るのを見る**
- [ ] **Step 5: 壊して確かめる**: `spi_bus_free` を消す → `MountFailureFreesTheBus` が落ちる

### Task 4: `SoundPlayer`

**Files:**
- Create: `include/rabcl_esp32/sound_player.hpp`、`src/sound_player.cpp`、`test/test_sound_player.cpp`
- Create: `test/fakes/freertos/semphr.h`、`test/fakes/esp_log.h`
- Modify: `test/fakes/freertos/task.h`、`test/fakes/esp_err.h`（`esp_err_to_name`）、`test/fakes/fake_state.hpp` / `.cpp`、`test/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 1〜3 のクラスと `fake_state`、`wav_builder.hpp`
- Produces: `rabcl_esp32::SOUND_QUEUE_DEPTH`（4）、`SOUND_PATH_MAX`（64）、`SOUND_CHUNK_SAMPLES`（480）、`struct SoundStatus`、`struct SoundPlayerConfig`（`sound_dir` の既定値は `nullptr`）、`class SoundPlayer`
- Produces（`fake_state::`）:
  - `std::vector<Task> & tasks()`（`entry`、`arg`、`name`、`stack`、`priority`、`notifications`）、`BaseType_t & task_create_result()`、`UBaseType_t & stack_high_water()`
  - `std::function<void(int n)> & on_sleep()`（n は 1 から。通知が無いまま `ulTaskNotifyTake` に入ったときに呼ぶ）、`int & sleeps()`
  - `void RunTask(size_t index = 0)`: 記録した関数を呼ぶ。眠るところで投げられた `TaskSleeps` を受けて戻る。関数が戻ってきたら `ADD_FAILURE`
  - `bool & mutex_create_fails()`、`int & mutexes_alive()`。取ったまま取り直したら `std::logic_error`
- テストの土台（`SoundPlayerTest`）: 一時フォルダを作って消す。`Tone(n)`（区別できる n サンプル。`i + 1` を入れる）を WAV にして置く `Put(path, samples)`。`MakeConfig()` は `sound_dir` に一時フォルダ、`set_amp` に記録する関数を入れる。アンプの記録は `std::vector<bool> amp_calls`、戻り値は `amp_result`

- [ ] **Step 1: テストを書く**
  - 始め方: `StartCreatesTheTask`（名前 `sound`、スタック 8192、優先度 1）、`SecondStartIsRejected`、`StartFailsWithoutAMutex`（`ESP_ERR_NO_MEM`、タスクを作らない）、`StartFailsWithoutATask`（`ESP_ERR_NO_MEM`、`mutexes_alive() == 0`）、`TaskTurnsTheAmpOffBeforeTheCodecStarts`（最初の `amp_calls` が false で、そのとき I2S はまだ作られていない）、`TaskStartsTheCodecThenTheSdCard`
  - 受け付け: `PlayBeforeStartIsRejected`、`PlayRejectsNullAndEmpty`、`PlayAcceptsA63CharPathAndRejects64`、`PlayRejectsAPendingPath`、`PlayRejectsThePathBeingPlayed`（書き込みのフックから同じパスを `Play` → false、別のパスは true）、`PlayRejectsTheFifthPendingPath`、`PlayAcceptsAPathAgainAfterItFinished`（眠るときのフックから）
  - 順に鳴らす: `PlaysFilesInOrder`（`written` が、無音 960 + a + b + 無音 2016）、`CountsPlayedFiles`
  - アンプ: `AmpTurnsOnBeforeAndOffAfterPlayback`（`amp_calls == {false, true, false}`、入れた直後に 0 が 960 サンプル、切る前に 0 が 2016 サンプル）、`AmpStaysOnBetweenQueuedFiles`、`AmpOnFailureIsRetriedAtTheNextFile`、`AmpOffFailureIsRetried`、`WorksWithoutSetAmp`
  - 鳴らせないとき: `CodecFailureDropsRequestsAndKeepsRunning`（`files_failed == 2`、`codec_ok == false`、眠る）、`SdFailureSkipsFiles`、`MissingFileIsSkippedAndTheNextPlays`、`WrongFormatIsSkipped`（44100 / ステレオ / 8 ビット）、`NullSoundDirSkipsFiles`、`TooLongFullPathIsSkipped`、`FileTruncatedWhilePlayingCountsAsFailed`、`WriteFailureWhilePlayingCountsAsFailed`
  - 警告音: `WarningLoopsTheFile`（2 周分が続けて書かれる）、`WarningUsesTheBeepWithoutAFile`、`WarningUsesTheBeepWhenTheFileIsShorterThan100Ms`（4799 サンプル → ブザー、4800 → ファイル）、`WarningUsesTheBeepWithoutWarningFile`、`WarningUsesTheBeepWithoutSdCard`、`WarningSwitchesToTheBeepWhenTheFileBecomesUnreadable`、`StatusReportsWarningFromFile`（フックの中で読む）
  - 割り込み: `WarningFadesOutTheVoice`（音声の 10 チャンク目のフックで入れる → 11 チャンク目が元の値 × `(479 − i) / 480`、12 チャンク目以降は書かれない、`files_played == 0`、`files_failed == 0`）、`WarningOffFadesOutTheWarning`、`VoiceQueuedDuringTheWarningPlaysAtTheLoopBoundary`、`VoiceDuringTheWarningIsNotInterrupted`、`WarningTurnedOffDuringThatVoiceDoesNotRestartTheWarning`
  - 音量: `VolumeRequestIsClampedAndApplied`、`OnlyTheLastOfTwoRequestsIsApplied`、`VolumeChangesBetweenChunks`
  - 不具合: `WarningWaitsBeforeRetryingAFailedWrite`（ずっと書けない。偽の時計で 5 秒たったら警告を切る → 書き込みの回数が 14 回以下、待ちは全部 50 tick）、`WarningResumesWhenWritesWorkAgain`（警告音の書き込みを 3 回失敗させてから成功させる → `delays()` に 50 tick が 3 回、そのあと警告音が周期の先頭から書かれる）
- [ ] **Step 2: ビルドが失敗するのを見る** → **Step 3: 偽物を足し、ファイルを移す**（`sound_dir` の既定値を `nullptr` に。不具合はまだ直さない）
- [ ] **Step 4: 上の不具合の 2 つのテストだけが落ち、ほかは通るのを見る**
- [ ] **Step 5: 不具合を直す**: `sound_player.cpp` の無名の名前空間に `constexpr uint32_t WARNING_RETRY_WAIT_MS = 500;` を足し、`RunWarning()` の書き込みの失敗の `break` の前に `vTaskDelay(pdMS_TO_TICKS(WARNING_RETRY_WAIT_MS));` を入れる → 全部通るのを見る
- [ ] **Step 6: 壊して確かめる**
  - `Play` の `strcmp(current_, path) != 0 &&` を消す → `PlayRejectsThePathBeingPlayed` が落ちる
  - `PlayFile` の `fread` のあとに `chunk_[0] = 0;` を入れる → `PlaysFilesInOrder` が落ちる
  - `SetAmp` の切る側の `AUDIO_BUFFER_MS +` を消す → `AmpTurnsOnBeforeAndOffAfterPlayback` が落ちる
  - `WARNING_FILE_MIN_BYTES` の判定を消す → `WarningUsesTheBeepWhenTheFileIsShorterThan100Ms` が落ちる
  - `PlayFile` の `FadeOut` を消す → `WarningFadesOutTheVoice` が落ちる

### Task 5: コンポーネントの依存、例、CI

**Files:**
- Create: `idf_component.yml`、`examples/sound_play/`（`CMakeLists.txt`、`platformio.ini`、`sdkconfig.defaults`、`boards/m5stack-stamp-p4.json`、`src/CMakeLists.txt`、`src/main.cpp`）
- Modify: `CMakeLists.txt`、`.github/workflows/ci.yml`

- [ ] **Step 1:** `idf_component.yml` に `espressif/esp_codec_dev: "^1.5.10"`。`CMakeLists.txt` の `SRCS` に 5 つ、`REQUIRES` に `esp_codec_dev esp_driver_i2s esp_driver_i2c esp_driver_spi fatfs sdmmc esp_timer`
- [ ] **Step 2:** `examples/sound_play`: `can_loop` と同じボードの定義と設定に、`CONFIG_FATFS_LFN_HEAP=y` を足す。`main.cpp` は、I2C のバスを作る → `SoundPlayerConfig` を組む（ピンとアドレスとフォルダ名は先頭の定数）→ `Start()` → `Play` → 5 秒ごとに `status()` を出す
- [ ] **Step 3:** `pio run -d examples/can_loop` と `pio run -d examples/sound_play`。Expected: 両方 SUCCESS、ライブラリのソースに警告なし
- [ ] **Step 4:** CI の `build-examples` に `examples/sound_play` のビルドを足す

### Task 6: rabcl_esp32 の README

- [ ] 設計書の「README」のとおりに直す。テンプレートと合わない点があれば、項目ごとに推奨を付けてユーザーに見せる
- [ ] 設計書に「実装のときに分かったこと」を足す
- [ ] **ユーザーの承認を待って、コミット**（設計書と計画 / 音のクラスとテスト / 例と CI / README）。**指示を待って push** し、CI が通るのを見る

### Task 7: gamma_turret_p4x_fw の切り替え

**Files（gamma_turret_p4x_fw）:**
- Create: `components/rabcl_esp32`（submodule）
- Delete: `src/` の `sound_format.hpp`、`wav_file.*`、`beep.*`、`audio_out.*`、`sd_card.*`、`sound_player.*`
- Modify: `src/CMakeLists.txt`、`src/idf_component.yml`、`src/sound_table.hpp`、`src/ui_table.hpp`、`src/main.cpp`、`src/bringup_test.cpp`

- [ ] **Step 1: 切り替える前の値を測る**（いまの HEAD のまま）: `corep4x` と `bringup_test` のサイズ、`dependencies.lock` の `esp_codec_dev` の版、単体テストの数、通常のファームウェアでリセット 10 回（3.3V が入る時刻、ホームが出る時刻）、立ち上げ確認アプリでホームを出して音を鳴らしながら IMU を 20 秒
- [ ] **Step 2:** submodule を足し、ファイルを消し、ビルドの設定とインクルード（`<rabcl_esp32/xxx.hpp>`）と名前を直す
- [ ] **Step 3:** `corep4x` と `bringup_test` をビルド、単体テスト。Expected: 両方 SUCCESS、`src/` の警告なし、テストの数が同じ
- [ ] **Step 4: 切り替えたあとの値を、Step 1 と同じ条件で測る**。警告音は、立ち上げ確認アプリで入れて切り、音声の途中でも入れる（耳での確認はユーザー）
- [ ] **Step 5:** README（依存、ファイルの表）を直し、設計書の「確認」に結果を書く
- [ ] **ユーザーの承認を待って、コミット**
