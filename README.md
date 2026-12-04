# rabcl_esp32
[![CI](https://github.com/rabbits-robotics/rabcl_esp32/actions/workflows/ci.yml/badge.svg)](https://github.com/rabbits-robotics/rabcl_esp32/actions/workflows/ci.yml)

Rabbits Common Library for ESP32。ESP-IDF の周辺機器ドライバ（TWAI / GPIO / UART / LEDC）を包んで、各 ESP32 ファームウェアから同じ形で使えるようにする ESP-IDF コンポーネント。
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

## ビルド・テスト

ユニットテストは実機なしで動く。`test/fakes/` の偽ヘッダをインクルードパスの先頭にして、ライブラリ本体をそのままビルドする。

```bash
cmake -S test -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Windows では Docker（rabbits_ws の Dev Container イメージ）か WSL で実行する。CI でも同じコマンドを回している。

本物のドライバと配線を通した確認は `examples/` で行う。`examples/can_loop` は CAN1 と CAN2 を直結して互いに送受信する試験で、そのフォルダで `pio run -t upload` して書き込む。

## 設計方針

- [rabcl](https://github.com/rabbits-robotics/rabcl)（プロトコルと制御、プラットフォーム非依存）とは独立にする。rabcl が作る CAN ペイロード（`uint8_t[8]`）は、そのまま `CanBus::Send` に渡せる
- コンストラクタはハードを触らない。`Start()` で初期化し、`esp_err_t` を返す
- ISR のコールバックは、キューとカウンタだけを更新する。ログは呼び出し側に任せる
- 機体固有の値（ピン、CAN ID、ゲイン）は持たない。各ファームウェアの側に置く
- クラスを足すときは、ユニットテストとセットにする。偽ヘッダは呼び出しを記録し、テストから ISR のコールバックを起こせるので、カウンタやバスオフからの回復のような論理を実機なしで確認できる

設計の経緯は [docs/](./docs/) にある。

## ライセンス

MIT。[LICENSE](./LICENSE) を参照。
