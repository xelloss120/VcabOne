// EXE のモニター（MonitorControl の中身）。メインの出力とは別に、選んだ出力デバイスを WASAPI（共有）で開き、出力の音を流す。
//   - 2 つのデバイスはサンプルレートが違うことがあり、同じでも時計が少しずつずれる。つなぐのは DriftResampler
//   - 音の処理のスレッド（push）は輪に書くだけ。開け閉め、一覧、設定の保存は画面のスレッド（1 秒ごとに見直す）
//   - 選んだ先は EXE の設定（monitorDevice）に保存する。メインの出力と同じデバイスには流さない（同じ音が二重に鳴るだけなので）
#pragma once

#include "../Plugin/MonitorControl.h"
#include "DriftResampler.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

class MonitorOutput final : public MonitorControl,
                            private juce::AudioIODeviceCallback,
                            private juce::AudioIODeviceType::Listener,
                            private juce::Timer
{
public:
    explicit MonitorOutput (juce::PropertySet* settings);
    ~MonitorOutput() override;

    // メインの出力のデバイスの名前（WASAPI・DirectSound のときだけ。比べられないときは空）を返す関数（外枠が入れる）
    std::function<juce::String()> mainOutput;

    void push (const float* data, int n, double sampleRate) noexcept override { resampler.push (data, n, sampleRate); }
    juce::StringArray outputNames() const override { return names; }
    juce::String mainOutputName() const override { return mainOutput ? mainOutput() : juce::String(); }
    juce::String selection() const override { return selected; }
    void select (const juce::String&) override;
    int listVersion() const override { return version; }
    juce::String status() const override { return statusText; }

private:
    juce::PropertySet* settings = nullptr;
    std::unique_ptr<juce::AudioIODeviceType> type;
    std::unique_ptr<juce::AudioIODevice> device;
    juce::String openName;   // 開いているデバイス
    juce::String selected;   // 選んだ先（selection()）
    juce::StringArray names;
    int version = 0;
    juce::String statusText;
    juce::String failedName; // 開けなかったデバイス（数秒おいて開き直す）
    int retryTicks = 0;

    DriftResampler resampler;
    std::vector<float> mono; // モニターのデバイスのスレッドだけが触る

    void reconcile(); // 選んだ先と今の状態を合わせる（開く・閉じる）
    void open (const juce::String& name);
    void close();
    juce::String desiredName (juce::String& why) const;

    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                           float* const* outputChannelData, int numOutputChannels, int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceListChanged() override;
    void timerCallback() override { reconcile(); }
};
