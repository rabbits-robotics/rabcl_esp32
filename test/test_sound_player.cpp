// SoundPlayer のテスト
//
// タスクは、fake_state::RunTask() がテストのスレッドでそのまま呼ぶ。タスクが「待つものが無くて眠る」
// ところで、テストへ戻ってくる。途中の操作は、偽物のフックから入れる:
//   fake_state::codec().on_write … n 回目（1 から）のコーデックへの書き込みの最初
//   fake_state::on_sleep()       … n 回目（1 から）に、タスクが眠ろうとしたとき
// 音のファイルは、PC の一時フォルダに、その場で作る。
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "fake_state.hpp"
#include "rabcl_esp32/sound_player.hpp"
#include "wav_builder.hpp"

using rabcl_esp32::FillWarningBeep;
using rabcl_esp32::SoundPlayer;
using rabcl_esp32::SoundPlayerConfig;
using rabcl_esp32::SoundStatus;
using rabcl_esp32::WarningBeepConfig;

namespace
{

using Samples = std::vector<int16_t>;

constexpr size_t CHUNK = 480;          // 1 回に書く量（10 ms）
constexpr size_t AMP_ON_PAD = 960;     // アンプを入れた直後の無音（20 ms）
constexpr size_t AMP_OFF_PAD = 2016;   // アンプを切る前の無音（送信バッファの 22 ms + 20 ms）
constexpr size_t AMP_ON_WRITES = 2;    // AMP_ON_PAD を書く回数

// 0 にならない、区別できる波形。first から始まり、1000 サンプルで繰り返す
Samples Pattern(size_t count, int16_t first = 1)
{
  Samples out(count);
  for (size_t i = 0; i < count; ++i) {
    out[i] = static_cast<int16_t>(first + static_cast<int16_t>(i % 1000));
  }
  return out;
}

Samples Silence(size_t count)
{
  return Samples(count, 0);
}

Samples Slice(const Samples & samples, size_t begin, size_t count)
{
  return Samples(samples.begin() + begin, samples.begin() + begin + count);
}

// 先頭の 1 倍から末尾の 0 倍まで、まっすぐ下げる
Samples Faded(Samples samples)
{
  const int32_t count = static_cast<int32_t>(samples.size());
  for (int32_t i = 0; i < count; ++i) {
    samples[i] = static_cast<int16_t>(static_cast<int32_t>(samples[i]) * (count - 1 - i) / count);
  }
  return samples;
}

// 既定の設定の警告のブザー音を、周期の先頭から count サンプル
Samples Beep(size_t count)
{
  Samples out(count);
  uint32_t phase = 0;
  FillWarningBeep(out.data(), out.size(), 0, &phase, WarningBeepConfig());
  return out;
}

Samples Concat(std::initializer_list<Samples> parts)
{
  Samples out;
  for (const Samples & part : parts) {
    out.insert(out.end(), part.begin(), part.end());
  }
  return out;
}

// 違うときに、最初に違う位置だけを出す（EXPECT_EQ だと、全部のサンプルが出てしまう）
void ExpectSamples(const Samples & expected, const Samples & actual)
{
  ASSERT_EQ(expected.size(), actual.size());
  const auto mismatch = std::mismatch(expected.begin(), expected.end(), actual.begin());
  if (mismatch.first != expected.end()) {
    ADD_FAILURE() << "samples differ at " << (mismatch.first - expected.begin()) << ": expected " <<
      *mismatch.first << ", actual " << *mismatch.second;
  }
}

struct AmpCall
{
  bool on;
  size_t written;  // 呼ばれた時点で、コーデックへ書かれていたサンプル数
};

class SoundPlayerTest : public ::testing::Test
{
protected:
  SoundPlayerTest()
  : dir_("rabcl_esp32_test_sound"), sound_dir_(dir_.path().string())
  {
  }

  void SetUp() override {fake_state::Reset();}
  void TearDown() override {fake_state::Reset();}

  SoundPlayerConfig MakeConfig()
  {
    SoundPlayerConfig config;
    config.audio.i2c_bus = &bus_;
    config.audio.i2c_addr = 0x18;
    config.audio.volume_percent = 70;
    config.sound_dir = sound_dir_.c_str();
    config.warning_file = "warn.wav";
    config.set_amp = [this](bool on) {
        amp_calls_.push_back(AmpCall{on, fake_state::codec().written.size()});
        fake_state::events().push_back(on ? "amp_on" : "amp_off");
        return on ? amp_on_result_ : amp_off_result_;
      };
    return config;
  }

  std::filesystem::path PathOf(const std::string & name) const {return dir_.path() / name;}

  void Put(const std::string & name, const Samples & samples)
  {
    wav_builder::WriteFile(PathOf(name), wav_builder::Wav(samples));
  }

  std::vector<bool> AmpStates() const
  {
    std::vector<bool> states;
    for (const AmpCall & call : amp_calls_) {
      states.push_back(call.on);
    }
    return states;
  }

  const Samples & Written() const {return fake_state::codec().written;}

  wav_builder::TempDir dir_;
  std::string sound_dir_;
  i2c_master_bus_t bus_ = {};
  std::vector<AmpCall> amp_calls_;
  bool amp_on_result_ = true;
  bool amp_off_result_ = true;
};

}  // namespace

// --- 始め方 ---

TEST_F(SoundPlayerTest, ConstructorDoesNotTouchHardware)
{
  SoundPlayer player(MakeConfig());
  EXPECT_TRUE(fake_state::tasks().empty());
  EXPECT_EQ(0, fake_state::mutexes_alive());
  EXPECT_TRUE(fake_state::events().empty());

  const SoundStatus status = player.status();
  EXPECT_FALSE(status.sd_mounted);
  EXPECT_FALSE(status.codec_ok);
  EXPECT_FALSE(status.warning_on);
  EXPECT_FALSE(status.warning_from_file);
  EXPECT_EQ(0u, status.files_played);
  EXPECT_EQ(0u, status.files_failed);
  EXPECT_EQ(0u, status.stack_free_bytes);
}

TEST_F(SoundPlayerTest, DefaultSoundDirIsNotSet)
{
  EXPECT_EQ(nullptr, SoundPlayerConfig().sound_dir);
  EXPECT_EQ(nullptr, SoundPlayerConfig().warning_file);
}

TEST_F(SoundPlayerTest, StartCreatesTheTask)
{
  SoundPlayer player(MakeConfig());
  EXPECT_EQ(ESP_OK, player.Start());
  ASSERT_EQ(1u, fake_state::tasks().size());
  const FakeTask & task = *fake_state::tasks()[0];
  EXPECT_EQ("sound", task.name);
  EXPECT_EQ(8192u, task.stack_bytes);
  EXPECT_EQ(1u, task.priority);
  EXPECT_EQ(static_cast<void *>(&player), task.arg);
  EXPECT_EQ(1, fake_state::mutexes_alive());
  // Start() は、コーデックと microSD を待たない
  EXPECT_TRUE(fake_state::events().empty());
}

TEST_F(SoundPlayerTest, SecondStartIsRejected)
{
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  EXPECT_EQ(ESP_ERR_INVALID_STATE, player.Start());
  EXPECT_EQ(1u, fake_state::tasks().size());
  EXPECT_EQ(1, fake_state::mutexes_alive());
}

TEST_F(SoundPlayerTest, StartFailsWithoutAMutex)
{
  SoundPlayer player(MakeConfig());
  fake_state::mutex_create_fails() = true;
  EXPECT_EQ(ESP_ERR_NO_MEM, player.Start());
  EXPECT_TRUE(fake_state::tasks().empty());
  EXPECT_FALSE(player.Play("a.wav"));

  fake_state::mutex_create_fails() = false;
  EXPECT_EQ(ESP_OK, player.Start());
}

TEST_F(SoundPlayerTest, StartFailsWithoutATask)
{
  SoundPlayer player(MakeConfig());
  fake_state::task_create_result() = pdFAIL;
  EXPECT_EQ(ESP_ERR_NO_MEM, player.Start());
  EXPECT_EQ(0, fake_state::mutexes_alive());
  EXPECT_FALSE(player.Play("a.wav"));
  player.SetWarning(true);  // タスクが無くても落ちない
  player.SetVolume(50);

  fake_state::task_create_result() = pdPASS;
  EXPECT_EQ(ESP_OK, player.Start());
  EXPECT_EQ(1u, fake_state::tasks().size());
}

TEST_F(SoundPlayerTest, TaskTurnsTheAmpOffThenStartsTheCodecThenTheSdCard)
{
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_EQ(
    (std::vector<std::string>{"amp_off", "i2s_new_channel", "esp_codec_dev_open", "spi_bus_initialize",
      "esp_vfs_fat_sdspi_mount"}),
    fake_state::events());
  EXPECT_TRUE(player.status().codec_ok);
  EXPECT_TRUE(player.status().sd_mounted);
  EXPECT_TRUE(Written().empty());
  EXPECT_EQ(1, fake_state::sleeps());
}

TEST_F(SoundPlayerTest, StatusReportsTheStackHighWaterMark)
{
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  fake_state::stack_high_water() = 3456;
  EXPECT_EQ(3456u, player.status().stack_free_bytes);
}

// --- Play の受け付け ---

TEST_F(SoundPlayerTest, PlayBeforeStartIsRejected)
{
  SoundPlayer player(MakeConfig());
  EXPECT_FALSE(player.Play("a.wav"));
}

TEST_F(SoundPlayerTest, PlayRejectsNullAndEmpty)
{
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  EXPECT_FALSE(player.Play(nullptr));
  EXPECT_FALSE(player.Play(""));
}

TEST_F(SoundPlayerTest, PlayAcceptsA63CharPathAndRejects64)
{
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  EXPECT_TRUE(player.Play(std::string(63, 'a').c_str()));
  EXPECT_FALSE(player.Play(std::string(64, 'b').c_str()));
  EXPECT_FALSE(player.Play(std::string(300, 'c').c_str()));
}

TEST_F(SoundPlayerTest, PlayRejectsAPendingPath)
{
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  EXPECT_TRUE(player.Play("a.wav"));
  EXPECT_TRUE(player.Play("b.wav"));
  EXPECT_FALSE(player.Play("a.wav"));
  EXPECT_FALSE(player.Play("b.wav"));
}

TEST_F(SoundPlayerTest, PlayRejectsThePathBeingPlayed)
{
  Put("a.wav", Pattern(2000));
  Put("b.wav", Pattern(500, 5001));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));

  bool same_accepted = true;
  bool other_accepted = false;
  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 2) {  // a.wav の 2 チャンク目
        same_accepted = player.Play("a.wav");
        other_accepted = player.Play("b.wav");
      }
    };
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_FALSE(same_accepted);
  EXPECT_TRUE(other_accepted);
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), Pattern(2000), Pattern(500, 5001), Silence(AMP_OFF_PAD)}), Written());
  EXPECT_EQ(2u, player.status().files_played);
}

TEST_F(SoundPlayerTest, PlayRejectsTheFifthPendingPath)
{
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  EXPECT_TRUE(player.Play("1.wav"));
  EXPECT_TRUE(player.Play("2.wav"));
  EXPECT_TRUE(player.Play("3.wav"));
  EXPECT_TRUE(player.Play("4.wav"));
  EXPECT_FALSE(player.Play("5.wav"));
}

TEST_F(SoundPlayerTest, PlayAcceptsAPathAgainAfterItFinished)
{
  Put("a.wav", Pattern(600));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));

  bool again = false;
  fake_state::on_sleep() = [&](int n) {
      if (n == 1) {
        again = player.Play("a.wav");
      }
    };
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_TRUE(again);
  EXPECT_EQ(2u, player.status().files_played);
  EXPECT_EQ(2, fake_state::sleeps());
}

TEST_F(SoundPlayerTest, TheQueueTakesFourMoreWhileOneIsPlaying)
{
  for (const char * name : {"1.wav", "2.wav", "3.wav", "4.wav", "5.wav"}) {
    Put(name, Pattern(100));
  }
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("1.wav"));

  int accepted = 0;
  bool sixth = true;
  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 1) {  // 1.wav を鳴らしている間
        for (const char * name : {"2.wav", "3.wav", "4.wav", "5.wav"}) {
          accepted += player.Play(name) ? 1 : 0;
        }
        sixth = player.Play("6.wav");
      }
    };
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_EQ(4, accepted);
  EXPECT_FALSE(sixth);
  EXPECT_EQ(5u, player.status().files_played);
}

// --- 順に鳴らす ---

TEST_F(SoundPlayerTest, PlaysFilesInOrder)
{
  Put("a.wav", Pattern(1000));
  Put("voice/b.wav", Pattern(700, 5001));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(player.Play("voice/b.wav"));
  ASSERT_TRUE(fake_state::RunTask());

  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), Pattern(1000), Pattern(700, 5001), Silence(AMP_OFF_PAD)}), Written());
  EXPECT_EQ(
    (std::vector<size_t>{480, 480, 480, 480, 40, 480, 220, 480, 480, 480, 480, 96}),
    fake_state::codec().write_sizes);
  const SoundStatus status = player.status();
  EXPECT_EQ(2u, status.files_played);
  EXPECT_EQ(0u, status.files_failed);
  EXPECT_FALSE(status.warning_on);
}

TEST_F(SoundPlayerTest, PlaysAFileWithExtraChunksFromTheDataOffset)
{
  const Samples samples = Pattern(300);
  wav_builder::WriteFile(
    PathOf("a.wav"),
    wav_builder::Riff({wav_builder::Fmt(), wav_builder::Chunk("LIST", wav_builder::Bytes(26, 0x11)),
      wav_builder::Data(samples)}));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(fake_state::RunTask());
  ExpectSamples(Concat({Silence(AMP_ON_PAD), samples, Silence(AMP_OFF_PAD)}), Written());
}

// --- アンプ ---

TEST_F(SoundPlayerTest, AmpTurnsOnBeforeAndOffAfterPlayback)
{
  Put("a.wav", Pattern(1000));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(fake_state::RunTask());

  ASSERT_EQ(3u, amp_calls_.size());
  EXPECT_FALSE(amp_calls_[0].on);  // タスクの最初
  EXPECT_TRUE(amp_calls_[1].on);
  EXPECT_EQ(0u, amp_calls_[1].written);  // 入れてから、無音を出す
  EXPECT_FALSE(amp_calls_[2].on);
  EXPECT_EQ(AMP_ON_PAD + 1000 + AMP_OFF_PAD, amp_calls_[2].written);  // 無音を出し終えてから、切る
  ExpectSamples(Concat({Silence(AMP_ON_PAD), Pattern(1000), Silence(AMP_OFF_PAD)}), Written());
}

TEST_F(SoundPlayerTest, AmpStaysOnBetweenQueuedFiles)
{
  Put("a.wav", Pattern(600));
  Put("b.wav", Pattern(600, 5001));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(player.Play("b.wav"));
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_EQ((std::vector<bool>{false, true, false}), AmpStates());
}

TEST_F(SoundPlayerTest, AmpOnFailureIsRetriedAtTheNextFile)
{
  Put("a.wav", Pattern(600));
  Put("b.wav", Pattern(600, 5001));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(player.Play("b.wav"));

  amp_on_result_ = false;
  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 1) {
        amp_on_result_ = true;  // a.wav の間に、入れられるようになる
      }
    };
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_EQ((std::vector<bool>{false, true, true, false}), AmpStates());
  // 入れるのに失敗しても、無音とファイルは書く。次のファイルで、もう一度入れて無音を出す
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), Pattern(600), Silence(AMP_ON_PAD), Pattern(600, 5001), Silence(AMP_OFF_PAD)}),
    Written());
  EXPECT_EQ(2u, player.status().files_played);
}

TEST_F(SoundPlayerTest, AmpThatNeverTurnsOnIsNotTurnedOff)
{
  Put("a.wav", Pattern(600));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  amp_on_result_ = false;
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_EQ((std::vector<bool>{false, true}), AmpStates());
  ExpectSamples(Concat({Silence(AMP_ON_PAD), Pattern(600)}), Written());
}

TEST_F(SoundPlayerTest, AmpOffFailureIsRetried)
{
  Put("a.wav", Pattern(600));
  Put("b.wav", Pattern(600, 5001));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));

  amp_off_result_ = false;
  fake_state::on_sleep() = [&](int n) {
      if (n == 1) {
        amp_off_result_ = true;
        player.Play("b.wav");
      }
    };
  ASSERT_TRUE(fake_state::RunTask());
  // 切るのに 2 回失敗（Play の通知が残っているので、すぐもう 1 回試す）。入ったままなので、
  // b.wav の前には入れ直さない。最後に切れる
  EXPECT_EQ((std::vector<bool>{false, true, false, false, false}), AmpStates());
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), Pattern(600), Silence(AMP_OFF_PAD), Silence(AMP_OFF_PAD), Pattern(600, 5001),
      Silence(AMP_OFF_PAD)}),
    Written());
}

TEST_F(SoundPlayerTest, WorksWithoutSetAmp)
{
  Put("a.wav", Pattern(600));
  SoundPlayerConfig config = MakeConfig();
  config.set_amp = nullptr;
  SoundPlayer player(config);
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(fake_state::RunTask());
  ExpectSamples(Concat({Silence(AMP_ON_PAD), Pattern(600), Silence(AMP_OFF_PAD)}), Written());
}

// --- 鳴らせないとき ---

TEST_F(SoundPlayerTest, CodecFailureDropsRequestsAndKeepsRunning)
{
  Put("a.wav", Pattern(600));
  fake_state::i2c_probe().fallback = ESP_ERR_TIMEOUT;  // コーデックが応答しない
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(player.Play("b.wav"));
  player.SetVolume(40);

  bool later = false;
  fake_state::on_sleep() = [&](int n) {
      if (n == 1) {
        later = player.Play("a.wav");
        player.SetWarning(true);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_TRUE(later);  // 受け取って、捨てる
  const SoundStatus status = player.status();
  EXPECT_FALSE(status.codec_ok);
  EXPECT_TRUE(status.sd_mounted);  // microSD は、コーデックが駄目でもマウントする
  EXPECT_EQ(0u, status.files_played);
  EXPECT_EQ(3u, status.files_failed);
  EXPECT_TRUE(Written().empty());
  EXPECT_EQ((std::vector<bool>{false}), AmpStates());
  EXPECT_EQ(2, fake_state::sleeps());
}

TEST_F(SoundPlayerTest, SdFailureSkipsFiles)
{
  Put("a.wav", Pattern(600));
  fake_state::sd().mount_result = ESP_ERR_TIMEOUT;
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(fake_state::RunTask());

  const SoundStatus status = player.status();
  EXPECT_TRUE(status.codec_ok);
  EXPECT_FALSE(status.sd_mounted);
  EXPECT_EQ(0u, status.files_played);
  EXPECT_EQ(1u, status.files_failed);
  EXPECT_TRUE(Written().empty());
  EXPECT_EQ((std::vector<bool>{false}), AmpStates());
}

TEST_F(SoundPlayerTest, MissingFileIsSkippedAndTheNextPlays)
{
  Put("a.wav", Pattern(600));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("missing.wav"));
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(fake_state::RunTask());

  EXPECT_EQ(1u, player.status().files_played);
  EXPECT_EQ(1u, player.status().files_failed);
  ExpectSamples(Concat({Silence(AMP_ON_PAD), Pattern(600), Silence(AMP_OFF_PAD)}), Written());
}

TEST_F(SoundPlayerTest, WrongFormatIsSkipped)
{
  const wav_builder::Bytes data = wav_builder::Data(Pattern(600));
  wav_builder::WriteFile(PathOf("rate.wav"), wav_builder::Riff({wav_builder::Fmt(1, 1, 44100, 16), data}));
  wav_builder::WriteFile(PathOf("stereo.wav"), wav_builder::Riff({wav_builder::Fmt(1, 2, 48000, 16), data}));
  wav_builder::WriteFile(PathOf("bits.wav"), wav_builder::Riff({wav_builder::Fmt(1, 1, 48000, 8), data}));
  wav_builder::WriteFile(PathOf("garbage.wav"), wav_builder::Bytes(500, 0x33));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  for (const char * name : {"rate.wav", "stereo.wav", "bits.wav", "garbage.wav"}) {
    ASSERT_TRUE(player.Play(name));
  }
  ASSERT_TRUE(fake_state::RunTask());

  EXPECT_EQ(0u, player.status().files_played);
  EXPECT_EQ(4u, player.status().files_failed);
  EXPECT_TRUE(Written().empty());
  EXPECT_EQ((std::vector<bool>{false}), AmpStates());
}

TEST_F(SoundPlayerTest, TheNextFilePlaysAfterAWrongFormat)
{
  wav_builder::WriteFile(
    PathOf("rate.wav"),
    wav_builder::Riff({wav_builder::Fmt(1, 1, 44100, 16), wav_builder::Data(Pattern(600))}));
  Put("a.wav", Pattern(600, 5001));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("rate.wav"));
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(fake_state::RunTask());

  EXPECT_EQ(1u, player.status().files_played);
  EXPECT_EQ(1u, player.status().files_failed);
  ExpectSamples(Concat({Silence(AMP_ON_PAD), Pattern(600, 5001), Silence(AMP_OFF_PAD)}), Written());
}

TEST_F(SoundPlayerTest, NullSoundDirSkipsFiles)
{
  Put("a.wav", Pattern(600));
  SoundPlayerConfig config = MakeConfig();
  config.sound_dir = nullptr;
  SoundPlayer player(config);
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_EQ(1u, player.status().files_failed);
  EXPECT_TRUE(Written().empty());
}

// sound_dir + "/" + パスが 191 文字（終端を入れて 192）までは開く
TEST_F(SoundPlayerTest, FullPathOf191CharsPlays)
{
  if (sound_dir_.size() >= 150) {
    GTEST_SKIP() << "the temporary directory path is too long for this test";
  }
  const std::string sub(185 - sound_dir_.size() - 1, 'd');
  const std::string deep = sound_dir_ + "/" + sub;
  ASSERT_EQ(185u, deep.size());
  wav_builder::WriteFile(std::filesystem::path(deep) / "x.wav", wav_builder::Wav(Pattern(600)));

  SoundPlayerConfig config = MakeConfig();
  config.sound_dir = deep.c_str();
  SoundPlayer player(config);
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("x.wav"));
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_EQ(1u, player.status().files_played);
}

TEST_F(SoundPlayerTest, TooLongFullPathIsSkipped)
{
  if (sound_dir_.size() >= 150) {
    GTEST_SKIP() << "the temporary directory path is too long for this test";
  }
  const std::string sub(186 - sound_dir_.size() - 1, 'd');
  const std::string deep = sound_dir_ + "/" + sub;
  ASSERT_EQ(186u, deep.size());
  wav_builder::WriteFile(std::filesystem::path(deep) / "x.wav", wav_builder::Wav(Pattern(600)));
  // 192 文字のパスを 191 文字に切った名前にも、鳴らせるファイルを置いておく。
  // 長さを確かめずに切ったパスを開くと、こちらが鳴ってしまう
  wav_builder::WriteFile(std::filesystem::path(deep) / "x.wa", wav_builder::Wav(Pattern(600, 5001)));

  SoundPlayerConfig config = MakeConfig();
  config.sound_dir = deep.c_str();
  SoundPlayer player(config);
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("x.wav"));
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_EQ(0u, player.status().files_played);
  EXPECT_EQ(1u, player.status().files_failed);
  EXPECT_TRUE(Written().empty());
}

TEST_F(SoundPlayerTest, FileTruncatedWhilePlayingCountsAsFailed)
{
  const Samples voice = Pattern(48000);
  Put("a.wav", voice);
  Put("b.wav", Pattern(600, 5001));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(player.Play("b.wav"));

  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 3) {
        // 開いているファイルを空にする（カードが抜けたときの代わり）。バッファに入っていた分までは読める
        std::error_code ec;
        std::filesystem::resize_file(PathOf("a.wav"), 0, ec);
        ASSERT_FALSE(ec) << ec.message();
      }
    };
  ASSERT_TRUE(fake_state::RunTask());

  EXPECT_EQ(1u, player.status().files_failed);
  EXPECT_EQ(1u, player.status().files_played);  // 次の b.wav は鳴る
  // a.wav は、先頭の一部だけが書かれている
  const size_t tail = 600 + AMP_OFF_PAD;
  ASSERT_GT(Written().size(), AMP_ON_PAD + 3 * CHUNK + tail);
  const size_t played = Written().size() - AMP_ON_PAD - tail;
  ASSERT_LT(played, voice.size());
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), Slice(voice, 0, played), Pattern(600, 5001), Silence(AMP_OFF_PAD)}), Written());
}

TEST_F(SoundPlayerTest, WriteFailureWhilePlayingCountsAsFailed)
{
  Put("a.wav", Pattern(2000));
  Put("b.wav", Pattern(600, 5001));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(player.Play("b.wav"));

  fake_state::codec().write_fails = [](size_t n) {return n == AMP_ON_WRITES + 3;};
  ASSERT_TRUE(fake_state::RunTask());

  EXPECT_EQ(1u, player.status().files_failed);
  EXPECT_EQ(1u, player.status().files_played);
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), Slice(Pattern(2000), 0, 2 * CHUNK), Pattern(600, 5001), Silence(AMP_OFF_PAD)}),
    Written());
}

// --- 警告音 ---

TEST_F(SoundPlayerTest, WarningLoopsTheFile)
{
  const Samples warn = Pattern(5000, 101);  // 480 × 10 + 200。1 周が 11 回の書き込み
  Put("warn.wav", warn);
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetWarning(true);
  EXPECT_TRUE(player.status().warning_on);

  bool from_file = false;
  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 5) {
        from_file = player.status().warning_from_file;
      }
      if (n == AMP_ON_WRITES + 22) {  // 2 周目の最後の書き込み
        player.SetWarning(false);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());

  EXPECT_TRUE(from_file);
  // 切った次のチャンク（3 周目の頭）で、音量を下げて止まる
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), warn, warn, Faded(Slice(warn, 0, CHUNK)), Silence(AMP_OFF_PAD)}), Written());
  const SoundStatus status = player.status();
  EXPECT_FALSE(status.warning_on);
  EXPECT_FALSE(status.warning_from_file);
  EXPECT_EQ(0u, status.files_played);  // 警告音は、音声の数に入れない
  EXPECT_EQ(0u, status.files_failed);
  EXPECT_EQ((std::vector<bool>{false, true, false}), AmpStates());
}

// 警告を入れて、ブザー音の 10 チャンクのあとで切る。鳴ったものを返す
class SoundPlayerBeepTest : public SoundPlayerTest
{
protected:
  void RunBeepWarning(const SoundPlayerConfig & config)
  {
    SoundPlayer player(config);
    ASSERT_EQ(ESP_OK, player.Start());
    player.SetWarning(true);
    fake_state::codec().on_write = [&](size_t n) {
        if (n == AMP_ON_WRITES + 5) {
          from_file_ = player.status().warning_from_file;
        }
        if (n == AMP_ON_WRITES + 10) {
          player.SetWarning(false);
        }
      };
    ASSERT_TRUE(fake_state::RunTask());
    files_failed_ = player.status().files_failed;
  }

  void ExpectBeep()
  {
    EXPECT_FALSE(from_file_);
    const Samples beep = Beep(11 * CHUNK);
    ExpectSamples(
      Concat({Silence(AMP_ON_PAD), Slice(beep, 0, 10 * CHUNK), Faded(Slice(beep, 10 * CHUNK, CHUNK)),
        Silence(AMP_OFF_PAD)}),
      Written());
    EXPECT_EQ(0u, files_failed_);
  }

  bool from_file_ = true;
  uint32_t files_failed_ = 0;
};

TEST_F(SoundPlayerBeepTest, WarningUsesTheBeepWithoutAFile)
{
  RunBeepWarning(MakeConfig());  // warn.wav を置いていない
  ExpectBeep();
}

TEST_F(SoundPlayerBeepTest, WarningUsesTheBeepWhenTheFileIsShorterThan100Ms)
{
  Put("warn.wav", Pattern(4799, 101));
  RunBeepWarning(MakeConfig());
  ExpectBeep();
}

TEST_F(SoundPlayerBeepTest, WarningUsesTheFileOf100Ms)
{
  const Samples warn = Pattern(4800, 101);
  Put("warn.wav", warn);
  RunBeepWarning(MakeConfig());
  EXPECT_TRUE(from_file_);
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), warn, Faded(Slice(warn, 0, CHUNK)), Silence(AMP_OFF_PAD)}), Written());
}

TEST_F(SoundPlayerBeepTest, WarningUsesTheBeepWithoutWarningFile)
{
  Put("warn.wav", Pattern(5000, 101));
  SoundPlayerConfig config = MakeConfig();
  config.warning_file = nullptr;
  RunBeepWarning(config);
  ExpectBeep();
}

TEST_F(SoundPlayerBeepTest, WarningUsesTheBeepWithoutSdCard)
{
  Put("warn.wav", Pattern(5000, 101));
  fake_state::sd().mount_result = ESP_ERR_TIMEOUT;
  RunBeepWarning(MakeConfig());
  ExpectBeep();
}

TEST_F(SoundPlayerBeepTest, WarningUsesTheBeepWhenTheFileHasAnotherFormat)
{
  wav_builder::WriteFile(
    PathOf("warn.wav"),
    wav_builder::Riff({wav_builder::Fmt(1, 1, 44100, 16), wav_builder::Data(Pattern(5000, 101))}));
  RunBeepWarning(MakeConfig());
  ExpectBeep();
}

TEST_F(SoundPlayerBeepTest, WarningUsesTheConfiguredBeep)
{
  SoundPlayerConfig config = MakeConfig();
  config.warning_file = nullptr;
  config.beep.freq_hz = 1000;
  config.beep.on_ms = 300;
  config.beep.period_ms = 600;
  config.beep.amplitude = 8000;
  RunBeepWarning(config);

  Samples beep(11 * CHUNK);
  uint32_t phase = 0;
  FillWarningBeep(beep.data(), beep.size(), 0, &phase, config.beep);
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), Slice(beep, 0, 10 * CHUNK), Faded(Slice(beep, 10 * CHUNK, CHUNK)),
      Silence(AMP_OFF_PAD)}),
    Written());
}

TEST_F(SoundPlayerTest, WarningBeepRepeatsEveryPeriod)
{
  SoundPlayerConfig config = MakeConfig();
  config.warning_file = nullptr;
  SoundPlayer player(config);
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetWarning(true);
  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 60) {  // 500 ms の周期（50 チャンク）を越えたところ
        player.SetWarning(false);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());

  const Samples period = Beep(24000);
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), period, Slice(period, 0, 10 * CHUNK), Faded(Slice(period, 10 * CHUNK, CHUNK)),
      Silence(AMP_OFF_PAD)}),
    Written());
}

TEST_F(SoundPlayerTest, WarningSwitchesToTheBeepWhenTheFileBecomesUnreadable)
{
  const Samples warn = Pattern(48000, 101);
  Put("warn.wav", warn);
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetWarning(true);

  bool from_file_before = false;
  bool from_file_after = true;
  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 3) {
        from_file_before = player.status().warning_from_file;
        std::error_code ec;
        std::filesystem::resize_file(PathOf("warn.wav"), 0, ec);
        ASSERT_FALSE(ec) << ec.message();
      }
      if (n == AMP_ON_WRITES + 60) {
        from_file_after = player.status().warning_from_file;
        player.SetWarning(false);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());

  EXPECT_TRUE(from_file_before);
  EXPECT_FALSE(from_file_after);
  // 無音 → ファイルの先頭の一部 → ブザー音（周期の先頭から）→ 音量を下げた 1 チャンク → 無音
  const Samples & written = Written();
  size_t from_warn = 0;
  while (AMP_ON_PAD + from_warn < written.size() && from_warn < warn.size() &&
    written[AMP_ON_PAD + from_warn] == warn[from_warn])
  {
    ++from_warn;
  }
  ASSERT_GT(from_warn, 3 * CHUNK);
  ASSERT_LT(from_warn, warn.size());
  ASSERT_GT(written.size(), AMP_ON_PAD + from_warn + CHUNK + AMP_OFF_PAD);
  const size_t beep_samples = written.size() - AMP_ON_PAD - from_warn - CHUNK - AMP_OFF_PAD;
  ASSERT_GT(beep_samples, 0u);
  ASSERT_EQ(0u, beep_samples % CHUNK);
  const Samples beep = Beep(beep_samples + CHUNK);
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), Slice(warn, 0, from_warn), Slice(beep, 0, beep_samples),
      Faded(Slice(beep, beep_samples, CHUNK)), Silence(AMP_OFF_PAD)}),
    written);
  EXPECT_EQ(0u, player.status().files_failed);
}

// --- 警告の割り込み ---

TEST_F(SoundPlayerTest, WarningFadesOutTheVoice)
{
  const Samples voice = Pattern(48000);
  Put("a.wav", voice);
  SoundPlayerConfig config = MakeConfig();
  config.warning_file = nullptr;
  SoundPlayer player(config);
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));

  bool again = false;
  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 10) {  // 音声の 10 チャンク目
        player.SetWarning(true);
      }
      if (n == AMP_ON_WRITES + 15) {  // 警告音の間。止められた音声は、もう「再生中」ではない
        again = player.Play("a.wav");
        player.SetWarning(false);
      }
    };
  fake_state::on_sleep() = [&](int) {};
  ASSERT_TRUE(fake_state::RunTask());

  // 音声の 11 チャンク目で音量を下げて止め、続きは鳴らさない。そのあと警告音。
  // 警告を切ると、次のチャンクで音量を下げて止まり、待たせた音声が頭から鳴る
  const Samples beep = Beep(5 * CHUNK);
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), Slice(voice, 0, 10 * CHUNK), Faded(Slice(voice, 10 * CHUNK, CHUNK)),
      Slice(beep, 0, 4 * CHUNK), Faded(Slice(beep, 4 * CHUNK, CHUNK)), voice, Silence(AMP_OFF_PAD)}),
    Written());
  EXPECT_TRUE(again);
  const SoundStatus status = player.status();
  EXPECT_EQ(1u, status.files_played);  // 止められた分は、数えない。鳴らし直した分だけ
  EXPECT_EQ(0u, status.files_failed);
  EXPECT_EQ((std::vector<bool>{false, true, false}), AmpStates());  // 間で、アンプを切らない
}

TEST_F(SoundPlayerTest, WarningDuringTheLastChunkLetsTheVoiceFinish)
{
  const Samples voice = Pattern(3 * CHUNK);
  Put("a.wav", voice);
  SoundPlayerConfig config = MakeConfig();
  config.warning_file = nullptr;
  SoundPlayer player(config);
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));
  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 3) {  // 音声の最後のチャンク
        player.SetWarning(true);
      }
      if (n == AMP_ON_WRITES + 5) {
        player.SetWarning(false);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());

  const Samples beep = Beep(3 * CHUNK);
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), voice, Slice(beep, 0, 2 * CHUNK), Faded(Slice(beep, 2 * CHUNK, CHUNK)),
      Silence(AMP_OFF_PAD)}),
    Written());
  EXPECT_EQ(1u, player.status().files_played);
}

TEST_F(SoundPlayerTest, VoiceQueuedDuringTheWarningPlaysAtTheLoopBoundaryWithoutBeingInterrupted)
{
  const Samples warn = Pattern(4800, 101);  // 1 周が、ちょうど 10 チャンク
  const Samples voice = Pattern(1000, 5001);
  Put("warn.wav", warn);
  Put("a.wav", voice);
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetWarning(true);

  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 5) {  // 警告音の 1 周目の途中
        EXPECT_TRUE(player.Play("a.wav"));
      }
      // 警告音 10 回 + 音声 3 回（480 + 480 + 40）のあと、警告音の 2 周目の 3 チャンク目で切る
      if (n == AMP_ON_WRITES + 10 + 3 + 3) {
        player.SetWarning(false);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());

  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), warn, voice, Slice(warn, 0, 3 * CHUNK), Faded(Slice(warn, 3 * CHUNK, CHUNK)),
      Silence(AMP_OFF_PAD)}),
    Written());
  EXPECT_EQ(1u, player.status().files_played);
}

TEST_F(SoundPlayerTest, OnlyOneQueuedVoicePlaysAtEachLoopBoundary)
{
  const Samples warn = Pattern(4800, 101);
  Put("warn.wav", warn);
  Put("a.wav", Pattern(480, 5001));
  Put("b.wav", Pattern(480, 7001));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetWarning(true);
  ASSERT_TRUE(player.Play("a.wav"));
  ASSERT_TRUE(player.Play("b.wav"));

  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 10 + 1 + 10 + 1 + 2) {  // 3 周目の 2 チャンク目
        player.SetWarning(false);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());

  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), warn, Pattern(480, 5001), warn, Pattern(480, 7001), Slice(warn, 0, 2 * CHUNK),
      Faded(Slice(warn, 2 * CHUNK, CHUNK)), Silence(AMP_OFF_PAD)}),
    Written());
  EXPECT_EQ(2u, player.status().files_played);
}

TEST_F(SoundPlayerTest, VoiceQueuedDuringTheBeepPlaysAtThePeriodBoundary)
{
  const Samples voice = Pattern(1000, 5001);
  Put("a.wav", voice);
  SoundPlayerConfig config = MakeConfig();
  config.warning_file = nullptr;
  SoundPlayer player(config);
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetWarning(true);

  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 5) {
        EXPECT_TRUE(player.Play("a.wav"));
      }
      // ブザー音の 1 周期（50 回）+ 音声 3 回のあと、2 周期目の 2 チャンク目で切る
      if (n == AMP_ON_WRITES + 50 + 3 + 2) {
        player.SetWarning(false);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());

  const Samples period = Beep(24000);
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), period, voice, Slice(period, 0, 2 * CHUNK), Faded(Slice(period, 2 * CHUNK, CHUNK)),
      Silence(AMP_OFF_PAD)}),
    Written());
  EXPECT_EQ(1u, player.status().files_played);
}

TEST_F(SoundPlayerTest, WarningTurnedOffDuringThatVoiceDoesNotRestartTheWarning)
{
  const Samples warn = Pattern(4800, 101);
  const Samples voice = Pattern(2000, 5001);
  Put("warn.wav", warn);
  Put("a.wav", voice);
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetWarning(true);
  ASSERT_TRUE(player.Play("a.wav"));

  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 10 + 2) {  // 音声の 2 チャンク目
        player.SetWarning(false);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());

  // 音声は最後まで鳴り、警告音の頭は鳴らない
  ExpectSamples(Concat({Silence(AMP_ON_PAD), warn, voice, Silence(AMP_OFF_PAD)}), Written());
  EXPECT_EQ(1u, player.status().files_played);
}

// --- 音量 ---

TEST_F(SoundPlayerTest, VolumeRequestIsClampedAndApplied)
{
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetVolume(150);
  fake_state::on_sleep() = [&](int n) {
      if (n == 1) {
        player.SetVolume(-3);
      }
      if (n == 2) {
        player.SetVolume(45);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());
  // 先頭の 70 は、コーデックを初期化したときの値
  EXPECT_EQ((std::vector<int>{70, 100, 0, 45}), fake_state::codec().volumes);
}

TEST_F(SoundPlayerTest, OnlyTheLastOfTwoRequestsIsApplied)
{
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetVolume(20);
  player.SetVolume(60);
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_EQ((std::vector<int>{70, 60}), fake_state::codec().volumes);
}

TEST_F(SoundPlayerTest, VolumeChangesBetweenChunksOfAVoice)
{
  Put("a.wav", Pattern(4800));
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  ASSERT_TRUE(player.Play("a.wav"));

  size_t volumes_at_next_chunk = 0;
  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 4) {
        player.SetVolume(30);
      }
      if (n == AMP_ON_WRITES + 5) {
        volumes_at_next_chunk = fake_state::codec().volumes.size();
      }
    };
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_EQ(2u, volumes_at_next_chunk);
  EXPECT_EQ((std::vector<int>{70, 30}), fake_state::codec().volumes);
  EXPECT_EQ(1u, player.status().files_played);  // 音量を変えても、再生は続く
}

TEST_F(SoundPlayerTest, VolumeChangesBetweenChunksOfTheWarning)
{
  SoundPlayerConfig config = MakeConfig();
  config.warning_file = nullptr;
  SoundPlayer player(config);
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetWarning(true);

  size_t volumes_at_next_chunk = 0;
  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 4) {
        player.SetVolume(30);
      }
      if (n == AMP_ON_WRITES + 5) {
        volumes_at_next_chunk = fake_state::codec().volumes.size();
        player.SetWarning(false);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());
  EXPECT_EQ(2u, volumes_at_next_chunk);
  EXPECT_EQ((std::vector<int>{70, 30}), fake_state::codec().volumes);
}

// --- 警告音の途中で、コーデックへ書けなくなったとき ---

TEST_F(SoundPlayerTest, WarningWaitsBeforeRetryingAFailedWrite)
{
  SoundPlayerConfig config = MakeConfig();
  config.warning_file = nullptr;
  SoundPlayer player(config);
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetWarning(true);

  // アンプを入れたあとは、ずっと書けない。偽の時計で 5 秒たったら、警告を切る
  fake_state::codec().write_fails = [](size_t n) {return n > AMP_ON_WRITES;};
  fake_state::codec().on_write = [&](size_t) {
      if (fake_state::now_us() >= 5000000) {
        player.SetWarning(false);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());  // 待たずにやり直すと、書き込みの上限に達して、ここで例外になる

  // 5 秒の間のやり直しは、500 ms に 1 回
  EXPECT_LE(fake_state::codec().write_calls, AMP_ON_WRITES + 12);
  ASSERT_FALSE(fake_state::delays().empty());
  for (const TickType_t ticks : fake_state::delays()) {
    EXPECT_EQ(pdMS_TO_TICKS(500), ticks);
  }
  EXPECT_FALSE(player.status().warning_on);
}

TEST_F(SoundPlayerTest, WarningResumesWhenWritesWorkAgain)
{
  SoundPlayerConfig config = MakeConfig();
  config.warning_file = nullptr;
  SoundPlayer player(config);
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetWarning(true);

  // 警告音の最初の 3 回の書き込みが失敗する
  fake_state::codec().write_fails = [](size_t n) {return n > AMP_ON_WRITES && n <= AMP_ON_WRITES + 3;};
  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 3 + 5) {
        player.SetWarning(false);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());

  EXPECT_EQ(std::vector<TickType_t>(3, pdMS_TO_TICKS(500)), fake_state::delays());
  // 書けるようになったら、周期の先頭から鳴り始める
  const Samples beep = Beep(6 * CHUNK);
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), Slice(beep, 0, 5 * CHUNK), Faded(Slice(beep, 5 * CHUNK, CHUNK)),
      Silence(AMP_OFF_PAD)}),
    Written());
}

TEST_F(SoundPlayerTest, WarningFromAFileRestartsFromItsHeadAfterARetry)
{
  const Samples warn = Pattern(4800, 101);
  Put("warn.wav", warn);
  SoundPlayer player(MakeConfig());
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetWarning(true);

  bool from_file = false;
  fake_state::codec().write_fails = [](size_t n) {return n > AMP_ON_WRITES && n <= AMP_ON_WRITES + 3;};
  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 3 + 2) {
        from_file = player.status().warning_from_file;
      }
      if (n == AMP_ON_WRITES + 3 + 5) {
        player.SetWarning(false);
      }
    };
  ASSERT_TRUE(fake_state::RunTask());

  EXPECT_EQ(std::vector<TickType_t>(3, pdMS_TO_TICKS(500)), fake_state::delays());
  EXPECT_TRUE(from_file);
  ExpectSamples(
    Concat({Silence(AMP_ON_PAD), Slice(warn, 0, 5 * CHUNK), Faded(Slice(warn, 5 * CHUNK, CHUNK)),
      Silence(AMP_OFF_PAD)}),
    Written());
  EXPECT_EQ(0u, player.status().files_failed);
}

// 警告を切ったあとの、音量を下げるチャンクが書けなかったとき。もう鳴らすものが無いので、待たない
TEST_F(SoundPlayerTest, WarningTurnedOffDoesNotWaitWhenTheLastWriteFails)
{
  SoundPlayerConfig config = MakeConfig();
  config.warning_file = nullptr;
  SoundPlayer player(config);
  ASSERT_EQ(ESP_OK, player.Start());
  player.SetWarning(true);

  fake_state::codec().on_write = [&](size_t n) {
      if (n == AMP_ON_WRITES + 5) {
        player.SetWarning(false);
      }
    };
  fake_state::codec().write_fails = [](size_t n) {return n == AMP_ON_WRITES + 6;};
  ASSERT_TRUE(fake_state::RunTask());

  EXPECT_TRUE(fake_state::delays().empty());
  ExpectSamples(Concat({Silence(AMP_ON_PAD), Beep(5 * CHUNK), Silence(AMP_OFF_PAD)}), Written());
  EXPECT_EQ((std::vector<bool>{false, true, false}), AmpStates());
}
