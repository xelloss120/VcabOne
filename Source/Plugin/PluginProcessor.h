// VcabOne のプラグイン（3 章・5 章）。音の処理は Chain（4 段）に任せ、ここでは
// パラメータ（単体 4 つの表に段の頭を付けたもの）、入力チャンネルの選択、全体のバイパス、遅延の報告、保存、試聴の切り替えを受け持つ。
// 画面の各段は、段ごとの窓口（DenoiseFace など）を通して、単体の画面と同じ形で値やメーターを読む。
#pragma once

#include "Chain.h"
#include "InputSelector.h"
#include "MonitorControl.h"
#include "Recorder.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <functional>

class VcabOneProcessor;

// 画面に送る音（モニター用）。オーディオのスレッドが書き、画面のスレッドが読む（VcabDenoise と同じ）
class AnalysisFifo
{
public:
    explicit AnalysisFifo (int size = 1 << 15) : fifo (size), buffer (static_cast<size_t> (size)) {}

    void push (const float* data, int n) noexcept
    {
        const auto scope = fifo.write (n);
        if (scope.blockSize1 > 0) std::copy (data, data + scope.blockSize1, buffer.begin() + scope.startIndex1);
        if (scope.blockSize2 > 0) std::copy (data + scope.blockSize1, data + scope.blockSize1 + scope.blockSize2, buffer.begin() + scope.startIndex2);
    }

    // 溜まっている分を全部取り出す
    int pull (std::vector<float>& out)
    {
        const int ready = fifo.getNumReady();
        out.resize (static_cast<size_t> (ready));
        const auto scope = fifo.read (ready);
        if (scope.blockSize1 > 0) std::copy (buffer.begin() + scope.startIndex1, buffer.begin() + scope.startIndex1 + scope.blockSize1, out.begin());
        if (scope.blockSize2 > 0) std::copy (buffer.begin() + scope.startIndex2, buffer.begin() + scope.startIndex2 + scope.blockSize2, out.begin() + scope.blockSize1);
        return ready;
    }

private:
    juce::AbstractFifo fifo;
    std::vector<float> buffer;
};

// 画面のスペクトル用に、音の処理のスレッドから音を渡す輪（VcabShift・VcabTone と同じ。書き手 1、読み手 1。ロックしない）
class SpectrumFifo
{
public:
    static constexpr int kSize = 1 << 15;

    void push (const float* x, int n)
    {
        int s1, n1, s2, n2;
        fifo.prepareToWrite (n, s1, n1, s2, n2);
        std::copy (x, x + n1, buffer.begin() + s1);
        std::copy (x + n1, x + n1 + n2, buffer.begin() + s2);
        fifo.finishedWrite (n1 + n2);
    }

    // 読めるだけ読む。返り値は読んだ数
    int pull (float* dst, int maxN)
    {
        int s1, n1, s2, n2;
        fifo.prepareToRead (maxN, s1, n1, s2, n2);
        std::copy (buffer.begin() + s1, buffer.begin() + s1 + n1, dst);
        std::copy (buffer.begin() + s2, buffer.begin() + s2 + n2, dst + n1);
        fifo.finishedRead (n1 + n2);
        return n1 + n2;
    }

private:
    juce::AbstractFifo fifo { kSize };
    std::array<float, kSize> buffer {};
};

// ---- 段ごとの窓口（画面用。単体のプロセッサーと同じ名前で、その段の値やメーターを出す） ----

class DenoiseFace
{
public:
    explicit DenoiseFace (VcabOneProcessor& o) : owner (o) {}
    juce::AudioProcessorValueTreeState& state();
    juce::String key (const char* singleKey) const { return "dn_" + juce::String (singleKey); }
    vcab::denoise::ParamValues currentParams() const;
    vcab::denoise::EngineMeters& meters();
    void requestLearning (bool start);
    void requestClearLearned();
    void resetParameters(); // この段の設定を初期値に戻す（学習したノイズは消さない）

    AnalysisFifo inputAnalysis, outputAnalysis;
    std::atomic<double> currentSampleRate { 48000 };

private:
    VcabOneProcessor& owner;
};

class ShiftFace
{
public:
    explicit ShiftFace (VcabOneProcessor& o) : owner (o) {}
    juce::AudioProcessorValueTreeState& state();
    juce::String key (const char* singleKey) const { return "sh_" + juce::String (singleKey); }
    juce::RangedAudioParameter* param (vcab::shift::P id) const;
    float value (vcab::shift::P id) const;
    vcab::shift::Settings currentSettings() const;
    const vcab::shift::EngineStatus& status() const;
    double sampleRate() const;
    int latency() const; // 全体の遅延（サンプル）
    void resetParameters();

    SpectrumFifo inputFifo, outputFifo;
    // グラフの表示（false: 追従、true: EQ）。画面を閉じて開き直しても保つ（保存はしない）
    bool eqView = false;
    // グラフを「可変」（高さに応じた可変の曲線。単体の 4.2）にしているか。true のときは eqView より優先する
    bool curveView = false;

private:
    VcabOneProcessor& owner;
};

class ToneFace
{
public:
    explicit ToneFace (VcabOneProcessor& o) : owner (o) {}
    juce::AudioProcessorValueTreeState& state();
    juce::String key (const char* singleKey) const { return "tn_" + juce::String (singleKey); }
    juce::RangedAudioParameter* param (vcab::tone::P id) const;
    float value (vcab::tone::P id) const;
    vcab::tone::Settings currentSettings() const;
    vcab::tone::EngineMeters& meters();
    double sampleRate() const;
    void resetParameters();
    // 削った音だけを聞く（保存しない）。オンにすると、デノイズの抑制ノイズ試聴は切れる（5.3）
    bool listenRemoved() const;
    void setListenRemoved (bool on);
    // 画面で EQ とディエッサーのどちらを出しているか（画面を閉じて開き直しても保つ。保存はしない）
    bool showDeess = false;

    SpectrumFifo inputFifo, outputFifo;

private:
    VcabOneProcessor& owner;
};

class LevelFace
{
public:
    explicit LevelFace (VcabOneProcessor& o) : owner (o) {}
    juce::AudioProcessorValueTreeState& state();
    juce::String key (const char* singleKey) const { return "lv_" + juce::String (singleKey); }
    juce::RangedAudioParameter* param (vcab::level::P id) const;
    float value (vcab::level::P id) const;
    vcab::level::Settings currentSettings() const;
    vcab::level::MeterRing& meters();
    void resetParameters();

private:
    VcabOneProcessor& owner;
};

class VcabOneProcessor : public juce::AudioProcessor,
                         private juce::AudioProcessorValueTreeState::Listener,
                         private juce::Timer
{
public:
    VcabOneProcessor();
    ~VcabOneProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    // 入力が止まった後の残り: デノイズの FIR（約 0.1 秒）、ボイチェンの断片と追従 EQ（約 0.1 秒）、レベルの余韻（リバーブ）
    double getTailLengthSeconds() const override;
    // ホストのバイパスを、全体のバイパスにつなぐ（中の処理を続けたまま、遅延の分遅らせた入力に 10ms で移る）
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& state() { return apvts; }
    vcab::one::Values currentValues() const;
    void resetAllParameters(); // すべての設定値を初期値に戻す（入力チャンネルと、学習したノイズは戻さない）
    void resetStage (vcab::one::Stage s); // その段だけ（段のオン/オフも含む）
    juce::RangedAudioParameter* stageParam (vcab::one::Stage s, int index) const; // まとめた項目は nullptr
    juce::RangedAudioParameter* onParam (vcab::one::Stage s) const { return onParams[static_cast<size_t> (s)]; }
    juce::RangedAudioParameter* inputChannelParam() const { return inputParam; }
    vcab::one::Chain& chain() { return processing; }
    int latency() const { return reportedLatency.load(); }
    double sampleRate() const { return currentRate.load(); }
    std::atomic<int> usedInputChannel { 0 }; // 自動のときに使っている入力チャンネル（0 = 1ch、1 = 2ch）
    std::atomic<bool> toneListen { false };

    DenoiseFace denoise { *this };
    ShiftFace shift { *this };
    ToneFace tone { *this };
    LevelFace level { *this };

    // EXE 版だけ、外枠が入れる。音声の設定画面を開く（VST3 では空のまま）
    std::function<void()> openAudioSettings;
    // EXE 版だけ、外枠が入れる。モニター（出力の音を別の出力デバイスにも流す。VST3 では nullptr のまま）
    std::atomic<MonitorControl*> monitor { nullptr };

    // 録音（8 章 d。直近 30 秒の入力と出力を WAV に保存する）
    Recorder recorder;

    // 画面で選んでいる段（画面を閉じて開き直しても保つ。保存はしない）
    int shownStage = 0;

private:
    juce::AudioProcessorValueTreeState apvts;
    std::array<std::atomic<float>*, vcab::denoise::kNumParams> dnRaw {};
    std::array<std::atomic<float>*, vcab::shift::kNumParams> shRaw {};
    std::array<std::atomic<float>*, vcab::tone::kNumParams> tnRaw {};
    std::array<std::atomic<float>*, vcab::level::kNumParams> lvRaw {};
    std::array<juce::RangedAudioParameter*, vcab::denoise::kNumParams> dnParams {};
    std::array<juce::RangedAudioParameter*, vcab::shift::kNumParams> shParams {};
    std::array<juce::RangedAudioParameter*, vcab::tone::kNumParams> tnParams {};
    std::array<juce::RangedAudioParameter*, vcab::level::kNumParams> lvParams {};
    std::array<juce::RangedAudioParameter*, vcab::one::kNumStages> onParams {};
    std::array<std::atomic<float>*, vcab::one::kNumStages> onRaw {};
    juce::RangedAudioParameter* bypassParam = nullptr;
    juce::RangedAudioParameter* inputParam = nullptr;
    std::atomic<float>* bypassRaw = nullptr;
    std::atomic<float>* inputRaw = nullptr;

    vcab::one::Chain processing;
    vcab::one::InputSelector selector;
    std::vector<float> mono, before, afterDenoise, afterShift, afterTone, mixCurve;
    int maxBlock = 0;
    std::atomic<double> currentRate { 48000.0 };

    // 全体のバイパス用に、入力チャンネルで選んだ音（処理の前）を溜める輪（バイパスしていない間も溜めて、切り替えた直後から遅らせた音を出せるようにする）
    std::vector<float> dryRing;
    int64_t dryPos = 0, dryMask = 0;
    float bypassMix = 0.0f, mixStep = 0.002f;
    bool firstBlock = true;

    // 処理の今の遅延。ホストへの報告（setLatencySamples）は、画面のスレッドのタイマーで行う（VcabShift と同じ）
    std::atomic<int> reportedLatency { 0 };

    void parameterChanged (const juce::String& id, float value) override;
    void timerCallback() override;
    void resetParams (const std::function<bool (const juce::String&)>& which);

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VcabOneProcessor)
};
