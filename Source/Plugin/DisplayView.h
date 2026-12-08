// 画面のグラフ（8 章）。左から、時間の流れ（直近 5 秒）、入出力の特性、メーター（入力・コンプ・リミッター・出力）。
// One のゲートは常に先読み（8 章 a）なので、ゲートが判定している音（デノイズの後の音）を、時間の流れに紫の線で重ね、
// メーターに「ゲート」の列を入力の左（処理の順）に置く。ゲートの閾値の印は、ゲートの列に付ける。
// 音の処理が 10ms ごとに書く値（vcab::level::MeterFrame）を、画面のタイマーで読んで描く。
#pragma once

#include "PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

class DisplayView : public juce::Component,
                    public juce::TooltipClient,
                    private juce::Timer
{
public:
    // 見えていない間は止める（One の段の画面を切り替えたとき。6.2「見えていない段のグラフは描かない」）
    // 見えている間だけ動かす（作った時点では動かさない）。見えたときは、見えていなかった間に溜まった分を捨ててから動かす
    void visibilityChanged() override;
    explicit DisplayView (LevelFace&);
    ~DisplayView() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    juce::String getTooltip() override; // マウスのある所（時間の流れ・入出力・メーター）の説明
    float shownOutputDb() const { return shownOut; } // One の流れの帯に出す出力の山（見えている間だけ新しくなる）

    static constexpr int kHistoryFrames = 500; // 5 秒（10ms ごと）

private:
    static constexpr float kMinDb = -72.0f, kMaxDb = 0.0f; // 大きさの目盛り（dBFS）
    static constexpr float kMaxReductionDb = 24.0f;        // 削り量のメーターの目盛り

    LevelFace& proc;
    vcab::level::Settings settings;

    // 時間の流れ（輪。historyPos が次に書く所）
    std::vector<vcab::level::MeterFrame> history;
    int historyPos = 0;
    vcab::level::MeterFrame latest;

    // メーターの表示（すぐ上がり、ゆっくり下がる）
    float shownIn = -120.0f, shownGate = -120.0f, shownOut = -120.0f, shownComp = 0.0f, shownLimiter = 0.0f;

    juce::Rectangle<int> historyArea, transferArea, meterArea;

    void timerCallback() override;
    void paintHistory (juce::Graphics&, juce::Rectangle<float>);
    void paintTransfer (juce::Graphics&, juce::Rectangle<float>);
    void paintMeters (juce::Graphics&, juce::Rectangle<float>);
};
