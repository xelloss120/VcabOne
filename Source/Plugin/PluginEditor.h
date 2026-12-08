// VcabOne の画面（6.2）。800 × 600。
//   上の段（約 30）: 名前。右に寄せて、モニタ（EXE だけ）、入力、オーディオ設定（EXE だけ）、録音の保存（8 章 d）、設定値初期化（全体）
//   段のタブ（約 38）: 4 段を処理の順に。押すとその段の画面に切り替わる。オフの段は暗く出す。右端に全体のバイパス、その間の真ん中に遅延
//   下（残り）: 選んだ段の画面（StagePage）
// 段のオン/オフは、各段の画面の名前の右（StagePage）。
#pragma once

#include "DenoisePage.h"
#include "LevelPage.h"
#include "LookAndFeel.h"
#include "ShiftPage.h"
#include "TonePage.h"

class VcabOneEditor : public juce::AudioProcessorEditor,
                      private juce::Timer
{
public:
    explicit VcabOneEditor (VcabOneProcessor&);
    ~VcabOneEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kWidth = 800, kHeight = 600;

private:
    // 段のタブ（処理の順）。押すと、その段の画面に切り替わる。オフの段は暗く出す
    class StageTab : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit StageTab (vcab::one::Stage);
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }

        std::function<void()> onSelect;
        bool selected = false;

    private:
        vcab::one::Stage stage;
    };

    // タブの下の線（選んだタブの下だけ開ける）。タブより手前、ツールチップより奥に出すため部品にする
    // （ツールチップは出るたびに一番手前に来る）
    class TabLine : public juce::Component
    {
    public:
        TabLine() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics&) override;
        juce::Range<int> gap; // 開ける所（この部品の中の x）
    };

    VcabOneProcessor& proc;
    VCLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltip { this, 600 };

    juce::ToggleButton bypassButton;
    juce::AudioProcessorValueTreeState::ButtonAttachment bypassAttachment;
    juce::Label inputLabel;
    juce::ComboBox inputCombo;
    juce::TextButton resetButton, audioSettingsButton;

    // モニター（EXE だけ）: 出力の音を流す先。1 = なし、2 = Windows の既定、3 〜 = デバイス（monitorNames の順）
    juce::Label monitorLabel;
    juce::ComboBox monitorCombo;
    juce::StringArray monitorNames;
    juce::String monitorMain;
    int monitorVersion = -1;
    void updateMonitorCombo();

    // 録音の保存（8 章 d。後から消す想定。中身は Recorder）
    juce::TextButton recordButton;
    std::unique_ptr<juce::FileChooser> recordChooser;
    int recordDoneTicks = 0; // 「保存しました」を出しておく残り（タイマーの回数）
    void saveRecording();
    void writeRecording (std::shared_ptr<Recorder::Take>, const juce::File& base);

    std::array<std::unique_ptr<StageTab>, vcab::one::kNumStages> tabs;
    std::array<std::atomic<float>*, vcab::one::kNumStages> stageOn {};
    TabLine tabLine;
    DenoisePage denoisePage;
    ShiftPage shiftPage;
    TonePage tonePage;
    LevelPage levelPage;
    std::array<StagePage*, vcab::one::kNumStages> pages {};

    juce::Rectangle<int> headerArea, tabsArea, latencyArea;
    juce::String latencyText;
    bool paused = false; // 最小化していて、段の画面とグラフを止めている

    void showStage (int index);
    void updateInputCombo();
    void updateTabs();
    void timerCallback() override;
};
