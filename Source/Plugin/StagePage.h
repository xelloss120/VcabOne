// 段の画面（6.2）の共通の部分。下の部分（800 × 約 526）に、選んだ段の画面を 1 つだけ出す。
// どの段の画面も、一番上の行に、その段の名前、その右に段のオン/オフ、右端に「設定値初期化」（その段だけを戻す）を置く。
#pragma once

#include "EditorStyle.h"
#include "PluginProcessor.h"

#include <juce_audio_processors/juce_audio_processors.h>

class StagePage : public juce::Component,
                  private juce::Timer
{
public:
    // 段の画面の一番上の行の高さ
    static constexpr int kPageHeader = 36;
    static constexpr int kButtonWidth = 120;

    StagePage (vcab::one::Stage s, juce::AudioProcessorValueTreeState& state, std::function<void()> resetStage);
    ~StagePage() override;

    // ツールチップを外に出すグラフ（LookAndFeel::setTooltipAvoid に渡す）
    virtual juce::Component* graph() = 0;

    void visibilityChanged() override;
    // 最小化している間は止める（タイマーを止め、グラフを隠す）。戻したら、見えていれば動かし直す
    void setPaused (bool shouldPause);
    void paint (juce::Graphics&) override;

protected:
    // 一番上の行を外した残り（各段の画面はここに並べる）。右端のボタンの左に、段ごとのボタンを置ける場所を返す
    juce::Rectangle<int> layoutHeader (juce::Rectangle<int>& area);
    // 確認の窓を出し、okText の側が押されたら onOk を呼ぶ（その前に画面が閉じられていたら呼ばない）
    void confirmThen (const char* title, const char* message, const char* okText, std::function<void()> onOk);
    virtual void tick() {} // 画面の更新（30 回/秒。見えていて、最小化していない間だけ）

    vcab::one::Stage stage;
    juce::TextButton resetButton;
    juce::ToggleButton onButton; // 段のオン/オフ（タイトルの右）
    juce::AudioProcessorValueTreeState::ButtonAttachment onAttachment;
    juce::Rectangle<int> headerArea;

private:
    bool paused = false;
    void updateRunning();
    void timerCallback() override { tick(); }
};
