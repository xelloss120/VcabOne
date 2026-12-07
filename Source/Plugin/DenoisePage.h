// デノイズの段の画面（VcabDenoise の画面から、上の段を除いて写したもの。6.2）。
// 単体の上の段にあった「詳細」は、この画面の一番上の行に移した。バイパスと入力チャンネルは One の上の段にまとめた。
#pragma once

#include "MonitorView.h"
#include "StagePage.h"

// 1 行分の操作（名前 + つまみ / スイッチ / 選択肢）
struct ParamRow
{
    vcab::denoise::P id;
    std::unique_ptr<juce::Label> label;
    std::unique_ptr<juce::Slider> slider;
    std::unique_ptr<juce::ToggleButton> toggle;
    std::unique_ptr<juce::ComboBox> combo;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> buttonAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttachment;

    juce::Component* control() const
    {
        if (slider) return slider.get();
        if (toggle) return toggle.get();
        return combo.get();
    }
    bool inlineToggle = false; // 名前をスイッチの横に書く行（名前の欄は使わない）
    juce::String baseTooltip;  // 選択欄: 全体の説明（選んでいる項目の説明は、その後ろに足す）
    int tooltipIndex = -1;     // 選択欄: ツールチップを、どの項目に合わせて作ったか
    void setVisible (bool v) const { label->setVisible (v && ! inlineToggle); control()->setVisible (v); }
    void setEnabled (bool e) const { label->setEnabled (e); control()->setEnabled (e); }
};

// 詳細の枠（スペクトルの上に重ねる）。枠の見出しと背景を描く
class DetailsPanel : public juce::Component
{
public:
    struct Box
    {
        juce::Rectangle<int> bounds;
        juce::String title;
    };
    std::vector<Box> boxes;
    void paint (juce::Graphics&) override;
};

class DenoisePage : public StagePage
{
public:
    explicit DenoisePage (DenoiseFace&);

    void paint (juce::Graphics&) override;
    void resized() override;
    juce::Component* graph() override { return &monitor; }

private:
    void tick() override;
    ParamRow& addRow (vcab::denoise::P id, juce::Component& parent);
    ParamRow& row (vcab::denoise::P id);
    juce::Rectangle<int> layoutDetailBox (juce::Rectangle<int> area, const char* title, const std::vector<vcab::denoise::P>& ids, int extraRows, int labelWidth);
    void layoutDetails();
    void setDetailsOpen (bool open);
    void updateEnabled();
    void updateStatus();
    void updateChoiceTooltips();
    void drawMeters (juce::Graphics&);

    DenoiseFace& face;
    std::vector<std::unique_ptr<ParamRow>> rows;
    juce::TextButton detailsButton, learnButton, clearLearnedButton;
    juce::Label learnStatus, reductionLabel, estimateLabel;
    bool shownLearning = false;
    juce::String shownStatus; // 学習の状態の文字（変わったときだけ書き換える）
    juce::Rectangle<int> stripArea, meterArea;

    MonitorView monitor;
    DetailsPanel details;
};
