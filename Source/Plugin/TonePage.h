// トーンの段の画面（VcabTone の画面から、上の段を除いて写したもの。6.2）。バイパスと入力チャンネルは One の上の段にまとめた。
// EQ とディエッサーの帯は、一番上の行の「ディエッサー」ボタンで切り替えて、同じ場所（EQ の帯の高さ）に出す。空いた分はグラフに回す。
#pragma once

#include "GraphView.h"
#include "StagePage.h"

#include <functional>

class TonePage : public StagePage
{
public:
    explicit TonePage (ToneFace&);

    void paint (juce::Graphics&) override;
    void resized() override;
    juce::Component* graph() override { return &graphView; }

private:
    // ドラッグで動かせる値を、隣のつまみの所で止めるバー（判定の下端 < 境目 < 判定の上端。6.2）
    class LimitedSlider : public juce::Slider
    {
    public:
        LimitedSlider() : juce::Slider (juce::Slider::LinearBar, juce::Slider::TextBoxLeft) {}
        std::function<double (double)> limit;
        double snapValue (double attempted, DragMode mode) override
        {
            const double v = juce::Slider::snapValue (attempted, mode);
            return limit ? limit (v) : v;
        }
    };

    struct Control
    {
        vcab::tone::P id;
        juce::Label label;
        std::unique_ptr<LimitedSlider> slider;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::ToggleButton> toggle;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> buttonAttachment;
    };

    // 削り量のメーター（ディエッサーの帯の中）
    class CutMeter : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit CutMeter (GraphView& g) : graph (g) {}
        void paint (juce::Graphics&) override;
        int labelWidth = 70; // 名前の欄の幅（上の「最大の削り量」の名前の欄と同じにする）
    private:
        GraphView& graph;
    };

    ToneFace& proc;
    std::vector<std::unique_ptr<Control>> controls;
    GraphView graphView;
    CutMeter meter { graphView };
    juce::ToggleButton listenButton;
    juce::TextButton deessButton;          // 押すと EQ の代わりにディエッサーを出す
    std::vector<juce::Component*> deessParts; // ディエッサーの帯の部品（切り替えで出し入れする。ほかは EQ の帯）
    juce::Label eqRowLabels[4]; // 形、増減、周波数、傾き・幅
    juce::Label eqTitles[3]; // 低域・中域・高域の見出し（カットはオン/オフのチェックボックスが見出し）
    juce::Rectangle<int> panelArea; // 操作の帯（EQ かディエッサー。paint で下地を描く）

    Control* control (vcab::tone::P id);
    Control& add (vcab::tone::P id, bool withLabel);
    void tick() override;
    void showPanel(); // EQ とディエッサーの、選んでいるほうの部品だけを出す
    bool isEqPart (juce::Component*) const;
};
