# rabcl_esp32
[![CI](https://github.com/rabbits-robotics/rabcl_esp32/actions/workflows/ci.yml/badge.svg)](https://github.com/rabbits-robotics/rabcl_esp32/actions/workflows/ci.yml)

Rabbits Common Library for ESP32。ESP-IDF の周辺機器ドライバ（TWAI / GPIO / UART / LEDC）を包むクラスと、microSD の WAV をスピーカーで鳴らすクラスを、各 ESP32 ファームウェアから同じ形で使えるようにする ESP-IDF コンポーネント。
ESP-IDF 5.5（PlatformIO + [pioarduino](https://github.com/pioarduino/platform-espressif32)）で使い、ESP32-P4 で動作を確認している。

## 構成

| ディレクトリ | 内容 |
|---|---|
| `include/rabcl_esp32/` / `src/` | ライブラリ本体（下の表） |
| `examples/` | 実機での動作確認用のプロジェクト |
| `test/` | gtest。`test/fakes/` に ESP-IDF / FreeRTOS の偽ヘッダ |
| `docs/` | 設計判断の記録 |

| クラス | 包むもの | 役割 |
|---|---|---|
| `CanBus` | esp_driver_twai | TWAI コントローラ 1 つ。`Send()` はドライバに積んだ時点で戻り、完了を待たない。バスオフは既定で自動回復する |
| `SerialPort` | esp_driver_uart | UART 1 ポート（8N1、フロー制御なし） |
| `HalfDuplexSerial` | esp_driver_uart | 半二重バス（ST3215 などのバスサーボ）。TX / RX が抵抗で 1 本の線に合流する配線向けに、送信のエコーを読み捨ててから応答を待つ |
| `PwmOut` | esp_driver_ledc | LEDC 1 チャネルのパルス幅出力（ESC / サーボ向け）。同じ周波数と分解能なら、複数で 1 つのタイマーを共有できる |
| `DebugLed` | esp_driver_gpio | LED 1 個。吸い込み / 吐き出しを設定で選ぶ |
| `SoundPlayer` | FreeRTOS のタスク、`AudioOut`、`SdCard` | 音の再生。microSD の WAV を、頼まれた順に 1 回ずつ鳴らす。警告を入れている間は、警告音を繰り返す（ファイルが読めなければブザー音）。コーデックと microSD の初期化はタスクの中で行い、`Start()` を呼んだ側は待たない |
| `AudioOut` | esp_driver_i2s、[esp_codec_dev](https://components.espressif.com/components/espressif/esp_codec_dev) | コーデック ES8311 と I2S への、PCM の書き込みと音量。コーデックの電源とスピーカーのアンプは扱わない |
| `SdCard` | esp_driver_spi、fatfs、sdmmc | SPI の microSD を FAT でマウントする。フォーマットはしない |
| `ParseWavHeader` / `IsPlayable` | — | WAV のヘッダの解釈（`wav_file.hpp`）。ハードウェアに触らない |
| `FillTone` / `FillWarningBeep` | — | 正弦波と、警告のブザー音の波形の生成（`beep.hpp`）。ハードウェアに触らない |

音の形式は、48 kHz、16 ビット、モノラルの PCM の 1 つだけ（`sound_format.hpp`）。

## 使い方

### ファームウェアから

`components/rabcl_esp32` に submodule として入れ、`src/CMakeLists.txt` の `REQUIRES` に `rabcl_esp32` を足す。

```bash
git submodule add https://github.com/rabbits-robotics/rabcl_esp32.git components/rabcl_esp32
```

```cpp
#include "rabcl_esp32/can_bus.hpp"

rabcl_esp32::CanBusConfig cfg;
cfg.tx = GPIO_NUM_23;
cfg.rx = GPIO_NUM_21;
cfg.bitrate = 1000000;
rabcl_esp32::CanBus can(cfg);
ESP_ERROR_CHECK(can.Start());

rabcl_esp32::CanFrame f;
f.id = 0x101;
f.dlc = 8;
can.Send(f, pdMS_TO_TICKS(100));  // 送信スロットが 100 ms 空かなければ ESP_ERR_TIMEOUT
while (can.Receive(f, 0)) { /* ... */ }
```

音を鳴らすときは、ピン、I2C のアドレス、フォルダ名を設定に入れて渡す。

```cpp
#include "rabcl_esp32/sound_player.hpp"

rabcl_esp32::SoundPlayerConfig cfg;
cfg.audio.i2c_bus = bus;        // 既にある I2C のバス（i2c_new_master_bus で作ったもの）
cfg.audio.i2c_addr = 0x18;      // ES8311
cfg.audio.mclk = GPIO_NUM_2;    // bclk / ws / dout と、cfg.sd のピンも同じように入れる
cfg.sound_dir = "/sdcard/sound";
cfg.warning_file = "warning.wav";                       // 無ければ、ブザー音で代わりに鳴る
cfg.set_amp = [](bool on) { /* スピーカーのアンプを入り切りする */ return true; };
static rabcl_esp32::SoundPlayer player(cfg);
ESP_ERROR_CHECK(player.Start());

player.Play("boot.wav");   // sound_dir からの相対パス。再生中なら、そのあとに鳴る
player.SetWarning(true);   // 入っている間、警告音を繰り返す
```

- `esp_codec_dev` は、このライブラリの `idf_component.yml` に書いてあるので、ビルドのときに ESP-IDF のコンポーネント管理が取得する（初回はネットワークが要る）。音を使わないファームウェアでも取得されるが、使っていないコードはリンクで落ちる
- コーデックの電源は、`Start()` の前に入れておく。スピーカーのアンプは、`set_amp` に渡した関数で入り切りする
- 8.3 形式より長い名前のファイルを読むには、`sdkconfig.defaults` に `CONFIG_FATFS_LFN_HEAP=y` を入れる

## ビルド・テスト

ユニットテストは実機なしで動く。`test/fakes/` の偽ヘッダをインクルードパスの先頭にして、ライブラリ本体をそのままビルドする。

```bash
cmake -S test -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

cmake と C++17 のコンパイラが要る。Windows では、cmake と ninja は PlatformIO が入れたもの（`~/.platformio/packages/tool-cmake`、`tool-ninja`）を使え、コンパイラは MinGW の g++ で通る（`cmake -S test -B build -G Ninja`）。初回は googletest を取得するのでネットワークが要る。CI でも同じコマンドを回している。

本物のドライバと配線を通した確認は `examples/` で行う。

| 例 | 内容 | 実機での確認 |
|---|---|---|
| `examples/can_loop` | CAN1 と CAN2 を直結して、互いに送受信する試験。そのフォルダで `pio run -t upload` して書き込む | している |
| `examples/sound_play` | `SoundPlayer` の使い方の見本。起動したら音声を 1 回鳴らし、30 秒ごとに警告音を 3 秒入れる | していない。CI でビルドだけ確かめている（音のクラスが、本物の ESP-IDF と `esp_codec_dev` でリンクまで通ること）。コーデックの電源とアンプを入れる処理は基板ごとに違うので、この例には入っていない |

## 設計方針

- [rabcl](https://github.com/rabbits-robotics/rabcl)（プロトコルと制御、プラットフォーム非依存）とは独立にする。rabcl が作る CAN ペイロード（`uint8_t[8]`）は、そのまま `CanBus::Send` に渡せる
- コンストラクタはハードを触らない。`Start()` で初期化し、`esp_err_t` を返す
- ISR のコールバックは、キューとカウンタだけを更新する。ログは呼び出し側に任せる
- 機体固有の値（ピン、CAN ID、ゲイン）は持たない。各ファームウェアの側に置く。音では、I2C のアドレス、フォルダ名、ファイル名、どの出来事でどの音を鳴らすかも、ファームウェアの側に置く。microSD のマウントの場所の既定値 `/sdcard` だけは、ESP-IDF の例と同じ慣例の値として持っている（`SdCardConfig::mount_point` で変えられる）
- 音の形式は 1 つに固定する。再生のたびに I2S の設定を変えずに済ませるため。違う形式の音声は、鳴らさずにログを出し、`files_failed` に数える。警告音のファイルが違う形式のときは、ブザー音で代わりに鳴らす
- `esp_codec_dev` への依存は、ライブラリの `idf_component.yml` に書く。使う側が入れたときだけビルドする形と比べて、ビルドの時間とバイナリの大きさに差が無かったので、単純な形にした
- 音のクラスは、タスクの中から警告のログを出す（開けなかったファイルの名前など）。再生は頼んだ側へ結果を返さないので、原因をログに残す。数は `SoundPlayer::status()` で読める
- クラスを足すときは、ユニットテストとセットにする。偽ヘッダは呼び出しを記録し、テストから ISR のコールバックを起こせるので、カウンタやバスオフからの回復のような論理を実機なしで確認できる

設計の経緯は [docs/](./docs/) にある。

## ライセンス

MIT。[LICENSE](./LICENSE) を参照。
