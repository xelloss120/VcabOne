// レベルの段の画面（VcabLevel の画面から、上の段を除いて写したもの。6.2）。バイパスと入力チャンネルは One の上の段にまとめた。
#pragma once

#include "DisplayView.h"
#include "StagePage.h"

class LevelPage : public StagePage
{
public:
    explicit LevelPage (LevelFace&);

    void paint (juce::Graphics&) override;
    void resized() override;
    juce::Component* graph() override { return &display; }

private:
    struct Control
    {
        vcab::level::P id;
        juce::Label label;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::ToggleButton> toggle;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> buttonAttachment;
    };

    LevelFace& proc;
    std::vector<std::unique_ptr<Control>> controls;
    DisplayView display;
    juce::Rectangle<int> gateArea, compArea, reverbArea, gainArea, limiterArea; // 操作の帯（paint で下地を描く）

    Control* control (vcab::level::P id);
    Control& add (vcab::level::P id, bool withLabel);
    void tick() override;
};
