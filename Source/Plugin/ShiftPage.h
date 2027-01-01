// ボイチェンの段の画面（VcabShift の画面から、上の段を除いて写したもの。6.2）。入力チャンネルは One の上の段にまとめた。
#pragma once

#include "SpectrumView.h"
#include "StagePage.h"

class ShiftPage : public StagePage
{
public:
    explicit ShiftPage (ShiftFace&);
    ~ShiftPage() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    juce::Component* graph() override { return &spectrum; }
    // 段を切り替えて見えなくなったら、「声に合わせる」を取りやめる（測っている間の探索下限 40Hz のまま残さないように）
    void visibilityChanged() override
    {
        if (! isVisible() && measuring)
            finishMeasure (false);
        StagePage::visibilityChanged();
    }

private:
    struct Row
    {
        vcab::shift::P id;
        juce::Label label;
        juce::Slider slider { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    ShiftFace& proc;
    std::vector<std::unique_ptr<Row>> rows; // 操作の帯のつまみ
    juce::ComboBox latencyCombo;            // 遅延モード（一番上の行。段のオン/オフの右）
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> latencyAttachment;
    SpectrumView spectrum;
    juce::Rectangle<int> stripArea; // 操作の帯（paint で下地を描く）

    // 「声に合わせる」: 探索下限を一時的に一番下にして声の高さを集め、低い側に余裕を足して探索下限にする（上限は変えない）
    juce::TextButton fitButton;
    // グラフの表示の切り替え（可変 / 追従 / EQ）。操作の帯の右の列に縦に並べる
    std::array<juce::TextButton, 3> viewButtons;
    bool measuring = false;
    double measureStart = 0.0;     // 測り始めた時刻（ms）
    double messageUntil = 0.0;     // ボタンに結果の文字を出しておく時刻（ms）
    float savedMin = 0.0f; // 測る前の探索下限（取りやめたときに戻す）
    std::vector<float> f0Samples;
    int64_t lastFrameCount = -1;

    void startMeasure();
    void finishMeasure (bool apply);
    void updateMeasure(); // タイマーごと: 声の高さを集め、足りたら（または時間切れで）終える
    void setParamValue (vcab::shift::P id, float v);

    void tick() override;
    Row* row (vcab::shift::P id);
};
