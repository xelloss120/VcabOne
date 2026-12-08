#include "StagePage.h"

using namespace editor;

StagePage::StagePage (vcab::one::Stage s, juce::AudioProcessorValueTreeState& state, std::function<void()> resetStage)
    : stage (s), onAttachment (state, vcab::one::keys::stageOn (s), onButton)
{
    const auto name = utf8 (vcab::one::stageName (s));
    onButton.setTooltip (name + utf8 ("のオン/オフ（オフの段は素通し。中の処理は続けるので、戻すとすぐに効きます）。"));
    addAndMakeVisible (onButton);
    resetButton.setButtonText (utf8 ("設定値初期化"));
    resetButton.setTooltip (name + utf8 ("の設定だけを初期値に戻します（段のオン/オフも戻します。ほかの段、入力チャンネル、学習したノイズは戻しません）。押すと確認が出ます。"));
    resetButton.onClick = [this, name, resetStage]
    {
        const auto message = name + utf8 ("の設定を初期値に戻します。よろしいですか？\n（ほかの段、入力チャンネル、学習したノイズ、オーディオデバイスの設定は変わりません）");
        confirmThen ("設定値初期化", message.toRawUTF8(), "初期化", resetStage);
    };
    addAndMakeVisible (resetButton);
}

StagePage::~StagePage()
{
    stopTimer();
}

void StagePage::visibilityChanged()
{
    updateRunning();
}

void StagePage::setPaused (bool shouldPause)
{
    if (paused == shouldPause)
        return;
    paused = shouldPause;
    updateRunning();
}

void StagePage::updateRunning()
{
    const bool run = isVisible() && ! paused;
    // グラフを先に出す（グラフは出るときに、見えていなかった間に溜まった音を捨てる。その後の tick で古い音をまとめて分析しないように）。
    // グラフは作った時点では隠してあり、タイマーも動いていない（まだ開いていない段のグラフを裏で動かさない）
    if (auto* g = graph())
        g->setVisible (run);
    if (run)
    {
        tick();
        startTimerHz (30);
    }
    else
        stopTimer();
}

juce::Rectangle<int> StagePage::layoutHeader (juce::Rectangle<int>& area)
{
    headerArea = area.removeFromTop (kPageHeader);
    auto h = headerArea.reduced (0, 4);
    resetButton.setBounds (h.removeFromRight (kButtonWidth));
    h.removeFromRight (6);
    // 段の名前（paint で描く）と、その右にオン/オフ
    const juce::Font font { juce::FontOptions (kFont + 1.0f, juce::Font::bold) };
    h.removeFromLeft (juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, utf8 (vcab::one::stageName (stage)))) + 10);
    onButton.setBounds (h.removeFromLeft (h.getHeight() + 4));
    h.removeFromLeft (10);
    return h;
}

void StagePage::paint (juce::Graphics& g)
{
    g.fillAll (kBackground);
    g.setColour (kText);
    g.setFont (juce::FontOptions (kFont + 1.0f, juce::Font::bold));
    g.drawText (utf8 (vcab::one::stageName (stage)), headerArea.withWidth (140), juce::Justification::centredLeft);
}

void StagePage::confirmThen (const char* title, const char* message, const char* okText, std::function<void()> onOk)
{
    auto options = juce::MessageBoxOptions()
                       .withIconType (juce::MessageBoxIconType::QuestionIcon)
                       .withTitle (utf8 (title))
                       .withMessage (utf8 (message))
                       .withButton (utf8 (okText))
                       .withButton (utf8 ("やめる"))
                       .withAssociatedComponent (this);
    juce::Component::SafePointer<StagePage> safeThis (this);
    juce::AlertWindow::showAsync (options, [safeThis, onOk = std::move (onOk)] (int result)
    {
        if (result == 1 && safeThis != nullptr)
            onOk();
    });
}
