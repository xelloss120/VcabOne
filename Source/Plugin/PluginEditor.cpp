#include "PluginEditor.h"
#include "EditorStyle.h"

using namespace editor;
using vcab::one::Stage;

namespace
{
constexpr int kHeader = 30;      // 上の段
constexpr int kTabs = 38;        // 段のタブの行
constexpr int kTabHeight = 30;
constexpr int kTabWidth = 120;
constexpr int kTabGap = 4;
constexpr int kButtonPadding = 18;    // 上の段のボタン: いちばん長い文字の幅 ＋ これ（ボタンの幅はそろえる）
constexpr int kInputComboWidth = 176; // 単体の入力チャンネルの選択欄と同じ幅（EXE は、モニタと 2 つ並べるので狭める）
constexpr int kItemGap = 6;           // 上の段のボタンの間
constexpr int kGroupGap = 12;         // 上の段のまとまりの間
constexpr int kLabelGap = 16;         // 名前（モニタ、入力）とプルダウンの間
constexpr int kTimerHz = 30;
constexpr int kPausedTimerHz = 10; // 最小化している間（戻したかを見るだけ）
constexpr float kOffAlpha = 0.4f; // オフの段のタブ

const char* const kStageTips[] = {
    "デノイズ: 部屋の雑音や機材のノイズを抑えます。押すと、この段の設定に切り替わります。",
    "ボイチェン: 声の高さと響きを変えます。押すと、この段の設定に切り替わります。",
    "トーン: EQ とディエッサーで音色を整えます。押すと、この段の設定に切り替わります。",
    "レベル: ゲート、コンプ、ゲイン、リバーブ、リミッターで大きさを整えます。押すと、この段の設定に切り替わります。",
};
} // namespace

// ---- 段のタブ ----

VcabOneEditor::StageTab::StageTab (Stage s)
    : stage (s)
{
    setTooltip (utf8 (kStageTips[static_cast<int> (s)]) + utf8 ("オフの段は暗く出ます（オン/オフは各段の画面の名前の右）。"));
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void VcabOneEditor::StageTab::paint (juce::Graphics& g)
{
    // 選んだタブは下の段の画面とつながる形（下の辺を開ける）。ほかは一段暗い下地
    auto r = getLocalBounds().toFloat().reduced (0.5f, 0.0f).withTrimmedTop (0.5f);
    juce::Path shape;
    shape.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight() + 6.0f, 5.0f, 5.0f, true, true, false, false);
    g.saveState();
    g.reduceClipRegion (getLocalBounds());
    g.setColour (selected ? kBackground : (isMouseOver() ? kPanel.brighter (0.15f) : kPanel));
    g.fillPath (shape);
    g.setColour (selected ? kFrame : juce::Colours::white.withAlpha (0.12f));
    g.strokePath (shape, juce::PathStrokeType (selected ? 1.5f : 1.0f));
    g.restoreState();

    g.setFont (juce::FontOptions (kFont, juce::Font::bold));
    g.setColour (selected ? kText : kText.withAlpha (0.75f));
    g.drawText (utf8 (vcab::one::stageName (stage)), getLocalBounds(), juce::Justification::centred);
}

void VcabOneEditor::StageTab::mouseUp (const juce::MouseEvent& e)
{
    if (e.mouseWasClicked() && onSelect)
        onSelect();
}

// ---- 画面 ----

VcabOneEditor::VcabOneEditor (VcabOneProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      bypassAttachment (p.state(), vcab::one::keys::bypass, bypassButton),
      denoisePage (p.denoise), shiftPage (p.shift), tonePage (p.tone), levelPage (p.level)
{
    setLookAndFeel (&lookAndFeel);

    bypassButton.setButtonText (utf8 ("バイパス"));
    bypassButton.setTooltip (utf8 ("4 段すべてを通さずに、入力をそのまま出します（遅延の分だけ遅らせて出します。中の処理は続けます）。ホストのバイパスと同じものです。"));
    addAndMakeVisible (bypassButton);

    // 入力チャンネル（4 段で 1 つ。「自動」の項目の文字が変わるので、パラメータとは自前でつなぐ）
    inputLabel.setText (utf8 ("入力"), juce::dontSendNotification);
    inputLabel.setColour (juce::Label::textColourId, kText);
    const auto inputTip = utf8 (vcab::denoise::paramDescription (vcab::denoise::P::inputChannel));
    inputLabel.setTooltip (inputTip);
    inputCombo.setTooltip (inputTip);
    addAndMakeVisible (inputLabel);
    addAndMakeVisible (inputCombo);
    inputCombo.onChange = [this]
    {
        const int index = inputCombo.getSelectedItemIndex();
        auto* param = proc.inputChannelParam();
        if (index < 0 || index == juce::roundToInt (param->convertFrom0to1 (param->getValue())))
            return;
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (static_cast<float> (index)));
        param->endChangeGesture();
    };

    resetButton.setButtonText (utf8 ("設定値初期化"));
    resetButton.setTooltip (utf8 ("4 段すべての設定を初期値に戻します（入力チャンネルと、学習したノイズは戻しません）。段ごとに戻すときは、各段の画面の「設定値初期化」を使います。押すと確認が出ます。"));
    resetButton.onClick = [this]
    {
        auto options = juce::MessageBoxOptions()
                           .withIconType (juce::MessageBoxIconType::QuestionIcon)
                           .withTitle (utf8 ("設定値初期化"))
                           .withMessage (utf8 ("4 段すべての設定を初期値に戻します。よろしいですか？\n（入力チャンネル、学習したノイズ、オーディオデバイスの設定は変わりません）"))
                           .withButton (utf8 ("初期化"))
                           .withButton (utf8 ("やめる"))
                           .withAssociatedComponent (this);
        juce::Component::SafePointer<VcabOneEditor> safe (this);
        juce::AlertWindow::showAsync (options, [safe] (int result)
        {
            if (safe != nullptr && result == 1)
                safe->proc.resetAllParameters();
        });
    };
    addAndMakeVisible (resetButton);

    // EXE 版だけ、オーディオの設定画面を開くボタン（「オプション」の中と同じ画面）
    audioSettingsButton.setButtonText (utf8 ("オーディオ設定"));
    audioSettingsButton.setTooltip (utf8 ("オーディオの設定画面（入出力の機器、サンプルレート、バッファの大きさ）を開きます。左上の「オプション」の中と同じ画面です。"));
    audioSettingsButton.onClick = [this]
    {
        if (proc.openAudioSettings)
            proc.openAudioSettings();
    };
    if (proc.openAudioSettings)
        addAndMakeVisible (audioSettingsButton);

    // EXE 版だけ、モニター（出力の音を、別の出力デバイスにも流す）
    if (proc.monitor.load() != nullptr)
    {
        monitorCombo.onChange = [this]
        {
            auto* m = proc.monitor.load();
            const int id = monitorCombo.getSelectedId();
            if (m == nullptr || id <= 0)
                return;
            const juce::String sel = id == 1 ? juce::String() : id == 2 ? juce::String (MonitorControl::kDefault) : monitorNames[id - 3];
            if (sel != m->selection())
                m->select (sel);
        };
        monitorLabel.setText (utf8 ("モニタ"), juce::dontSendNotification);
        monitorLabel.setColour (juce::Label::textColourId, kText);
        addAndMakeVisible (monitorLabel);
        addAndMakeVisible (monitorCombo);
        updateMonitorCombo();
    }

    recordButton.setButtonText (utf8 ("録音の保存"));
    recordButton.setTooltip (utf8 ("直近 30 秒の入力と出力を、WAV（32 ビット浮動小数点）で保存します。押した瞬間までの音を写し取ってから、保存先を聞きます。\n"
                                   "入力は素の音（入力チャンネルを選ぶ前の全チャンネル。片方のチャンネルを使っていなければ、使っている側の音を両方に入れます）、出力は VcabOne が出している音です。"
                                   "名前の後ろに _in と _out を付けた 2 つのファイルになります。始めてから 30 秒たっていなければ、その分だけです。"));
    recordButton.onClick = [this] { saveRecording(); };
    addAndMakeVisible (recordButton);

    pages = { &denoisePage, &shiftPage, &tonePage, &levelPage };
    for (int i = 0; i < vcab::one::kNumStages; ++i)
    {
        auto& tab = tabs[static_cast<size_t> (i)];
        tab = std::make_unique<StageTab> (static_cast<Stage> (i));
        tab->onSelect = [this, i] { showStage (i); };
        addAndMakeVisible (*tab);
        stageOn[static_cast<size_t> (i)] = p.state().getRawParameterValue (vcab::one::keys::stageOn (static_cast<Stage> (i)));
        addChildComponent (*pages[static_cast<size_t> (i)]);
    }
    addAndMakeVisible (tabLine); // タブより後に足して、タブより手前に出す

    setSize (kWidth, kHeight);
    showStage (juce::jlimit (0, vcab::one::kNumStages - 1, proc.shownStage));
    timerCallback();
    startTimerHz (kTimerHz);
}

VcabOneEditor::~VcabOneEditor()
{
    stopTimer();
    lookAndFeel.setTooltipAvoid (nullptr, nullptr);
    setLookAndFeel (nullptr);
}

void VcabOneEditor::showStage (int index)
{
    proc.shownStage = index;
    for (int i = 0; i < vcab::one::kNumStages; ++i)
    {
        const bool shown = i == index;
        pages[static_cast<size_t> (i)]->setVisible (shown);
        tabs[static_cast<size_t> (i)]->selected = shown;
        tabs[static_cast<size_t> (i)]->repaint();
    }
    const auto sel = tabs[static_cast<size_t> (index)]->getBounds();
    tabLine.gap = { sel.getX(), sel.getRight() };
    tabLine.repaint();
    lookAndFeel.setTooltipAvoid (pages[static_cast<size_t> (index)]->graph(), this); // グラフの説明は、グラフの外に出す
}

// ---- 録音の保存（8 章 d） ----

void VcabOneEditor::saveRecording()
{
    auto take = proc.recorder.take(); // 押した瞬間の分（保存先を選んでいる間の音は入らない）
    if (take == nullptr)
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::InfoIcon)
                                          .withTitle (utf8 ("録音の保存"))
                                          .withMessage (utf8 ("まだ録った音がありません（音が流れ始めてから押してください）。"))
                                          .withButton ("OK")
                                          .withAssociatedComponent (this),
                                      nullptr);
        return;
    }
    const auto name = juce::Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S");
    recordChooser = std::make_unique<juce::FileChooser> (utf8 ("録音の保存先（_in と _out の 2 つのファイルになります）"),
                                                         Recorder::lastFolder().getChildFile (name + ".wav"), "*.wav");
    juce::Component::SafePointer<VcabOneEditor> safe (this);
    recordChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles, [safe, take] (const juce::FileChooser& fc)
    {
        const auto chosen = fc.getResult();
        if (safe == nullptr || chosen == juce::File())
            return;
        Recorder::setLastFolder (chosen.getParentDirectory());
        // 名前.wav と選ばれても、名前_in.wav と名前_out.wav にする
        const auto base = chosen.hasFileExtension ("wav") ? chosen.withFileExtension ("") : chosen;
        if (Recorder::inFile (base).exists() || Recorder::outFile (base).exists())
        {
            auto options = juce::MessageBoxOptions()
                               .withIconType (juce::MessageBoxIconType::QuestionIcon)
                               .withTitle (utf8 ("録音の保存"))
                               .withMessage (utf8 ("同じ名前のファイルがあります。上書きしますか？\n") + Recorder::outFile (base).getFullPathName())
                               .withButton (utf8 ("上書き"))
                               .withButton (utf8 ("やめる"))
                               .withAssociatedComponent (safe.getComponent());
            juce::AlertWindow::showAsync (options, [safe, take, base] (int result)
            {
                if (safe != nullptr && result == 1)
                    safe->writeRecording (take, base);
            });
            return;
        }
        safe->writeRecording (take, base);
    });
}

void VcabOneEditor::writeRecording (std::shared_ptr<Recorder::Take> take, const juce::File& base)
{
    recordButton.setEnabled (false);
    recordButton.setButtonText (utf8 ("保存中…"));
    juce::Component::SafePointer<VcabOneEditor> safe (this);
    proc.recorder.save (std::move (take), base, [safe] (bool ok, juce::String error)
    {
        if (safe == nullptr)
            return;
        safe->recordButton.setEnabled (true);
        safe->recordButton.setButtonText (utf8 (ok ? "保存しました" : "録音の保存"));
        safe->recordDoneTicks = ok ? kTimerHz * 2 : 0;
        if (! ok)
            juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                              .withIconType (juce::MessageBoxIconType::WarningIcon)
                                              .withTitle (utf8 ("録音の保存"))
                                              .withMessage (error)
                                              .withButton ("OK")
                                              .withAssociatedComponent (safe.getComponent()),
                                          nullptr);
    });
}

// ---- モニター（EXE だけ） ----

void VcabOneEditor::updateMonitorCombo()
{
    auto* m = proc.monitor.load();
    if (m == nullptr)
        return;
    const auto main = m->mainOutputName();
    if (m->listVersion() != monitorVersion || main != monitorMain)
    {
        // 一覧を作り直す（メインの出力と同じデバイスは、選べないよう薄くする）
        monitorVersion = m->listVersion();
        monitorMain = main;
        monitorNames = m->outputNames();
        monitorCombo.clear (juce::dontSendNotification);
        monitorCombo.addItem (utf8 ("なし"), 1);
        const auto defaultName = monitorNames.isEmpty() ? juce::String() : monitorNames[0];
        monitorCombo.addItem (utf8 ("Windows の既定（") + defaultName + utf8 ("）"), 2);
        monitorCombo.setItemEnabled (2, defaultName.isNotEmpty() && defaultName != main);
        monitorCombo.addSeparator();
        for (int i = 0; i < monitorNames.size(); ++i)
        {
            monitorCombo.addItem (monitorNames[i], i + 3);
            monitorCombo.setItemEnabled (i + 3, monitorNames[i] != main);
        }
    }
    // 選んでいる先（一覧にないデバイスを選んでいたら、その名前を出す）
    const auto sel = m->selection();
    int id = 1;
    if (sel == MonitorControl::kDefault)
        id = 2;
    else if (sel.isNotEmpty())
        id = monitorNames.contains (sel) ? monitorNames.indexOf (sel) + 3 : 0;
    if (id == 0)
        monitorCombo.setText (sel, juce::dontSendNotification);
    else if (monitorCombo.getSelectedId() != id)
        monitorCombo.setSelectedId (id, juce::dontSendNotification);

    auto tip = utf8 ("モニタ: VcabOne の出力の音を、選んだ出力デバイスにも流します（Windows の「このデバイスを聴く」と同じことです）。"
                     "自分の声を聞くためのもので、メインの出力より 20〜30ms ほど遅れます。メインの出力と同じデバイスは選べません。");
    const auto status = m->status();
    if (status.isNotEmpty())
        tip << "\n" << status;
    if (monitorCombo.getTooltip() != tip)
    {
        monitorCombo.setTooltip (tip);
        monitorLabel.setTooltip (tip);
    }
}

void VcabOneEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBackground);
    g.setColour (kText);
    g.setFont (juce::FontOptions (kFont + 3.0f, juce::Font::bold));
    g.drawText ("VcabOne", headerArea.withWidth (100), juce::Justification::centredLeft);

    g.setColour (kText);
    g.setFont (juce::FontOptions (kFont));
    g.drawText (latencyText, latencyArea, juce::Justification::centred);
}

void VcabOneEditor::TabLine::paint (juce::Graphics& g)
{
    const float y = static_cast<float> (getHeight()) * 0.5f;
    g.setColour (kFrame);
    g.drawLine (0.0f, y, static_cast<float> (gap.getStart()) + 0.75f, y, 1.5f);
    g.drawLine (static_cast<float> (gap.getEnd()) - 0.75f, y, static_cast<float> (getWidth()), y, 1.5f);
}

void VcabOneEditor::resized()
{
    auto r = getLocalBounds().reduced (kMargin, 0);
    const juce::Font font { juce::FontOptions (kFont) };
    auto textWidth = [&font] (const juce::String& t) { return juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, t)); };

    // 上の段: 名前。右に寄せて、モニタ（EXE だけ）、入力、オーディオ設定（EXE だけ）、録音の保存、設定値初期化。
    // ボタンはボタンどうし、プルダウンはプルダウンどうしで幅をそろえる
    headerArea = r.removeFromTop (kHeader);
    {
        auto h = headerArea.reduced (0, 2);
        const juce::Font titleFont { juce::FontOptions (kFont + 3.0f, juce::Font::bold) };
        h.removeFromLeft (juce::roundToInt (juce::GlyphArrangement::getStringWidth (titleFont, "VcabOne")) + 10);
        int buttonWidth = 0;
        for (auto* b : { &audioSettingsButton, &recordButton, &resetButton })
            if (b->isVisible())
                buttonWidth = std::max (buttonWidth, textWidth (b->getButtonText()) + kButtonPadding);
        resetButton.setBounds (h.removeFromRight (buttonWidth));
        h.removeFromRight (kItemGap);
        recordButton.setBounds (h.removeFromRight (buttonWidth));
        if (audioSettingsButton.isVisible())
        {
            h.removeFromRight (kItemGap);
            audioSettingsButton.setBounds (h.removeFromRight (buttonWidth));
        }
        h.removeFromRight (kGroupGap);
        const bool monitorShown = monitorCombo.isVisible();
        const int inputLabelWidth = textWidth (inputLabel.getText()) + kLabelGap;
        const int monitorLabelWidth = monitorShown ? textWidth (monitorLabel.getText()) + kLabelGap : 0;
        const int comboWidth = monitorShown ? std::min (kInputComboWidth, (h.getWidth() - inputLabelWidth - monitorLabelWidth - kGroupGap) / 2)
                                            : kInputComboWidth;
        inputCombo.setBounds (h.removeFromRight (comboWidth));
        inputLabel.setBounds (h.removeFromRight (inputLabelWidth));
        if (monitorShown)
        {
            h.removeFromRight (kGroupGap);
            monitorCombo.setBounds (h.removeFromRight (comboWidth));
            monitorLabel.setBounds (h.removeFromRight (monitorLabelWidth));
        }
    }

    // 段のタブ（処理の順）、右端にバイパス、その間の真ん中に遅延
    tabsArea = r.removeFromTop (kTabs);
    {
        auto t = tabsArea;
        bypassButton.setBounds (t.removeFromRight (textWidth (bypassButton.getButtonText()) + 34).withTrimmedBottom (2)); // チェックボックスと文字の分だけ
        t = t.removeFromBottom (kTabHeight);
        for (auto& tab : tabs)
        {
            tab->setBounds (t.removeFromLeft (kTabWidth));
            t.removeFromLeft (kTabGap);
        }
        latencyArea = t.withTrimmedBottom (2); // タブの右端とバイパスの間の真ん中
    }

    tabLine.setBounds (0, tabsArea.getBottom() - 2, getWidth(), 3);
    {
        const auto sel = tabs[static_cast<size_t> (juce::jlimit (0, vcab::one::kNumStages - 1, proc.shownStage))]->getBounds();
        tabLine.gap = { sel.getX(), sel.getRight() };
    }

    // 段の画面（残り全部。どの段も同じ場所。タブの下の線の分をあける）
    const auto pageArea = getLocalBounds().withTrimmedTop (kHeader + kTabs + 2);
    for (auto* p : pages)
        p->setBounds (pageArea);
}

void VcabOneEditor::updateInputCombo()
{
    // 入力チャンネルの「自動」に、いま使っているチャンネルを添える
    const auto text = utf8 ("自動（") + (proc.usedInputChannel.load() == 1 ? "2" : "1") + utf8 ("ch を使用中）");
    const auto& choices = vcab::denoise::spec (vcab::denoise::P::inputChannel).choices;
    if (inputCombo.getItemText (0) != text && ! inputCombo.isPopupActive())
    {
        inputCombo.clear (juce::dontSendNotification);
        inputCombo.addItem (text, 1);
        for (size_t i = 1; i < choices.size(); ++i)
            inputCombo.addItem (utf8 (choices[i]), static_cast<int> (i) + 1);
    }
    auto* param = proc.inputChannelParam();
    const int index = juce::roundToInt (param->convertFrom0to1 (param->getValue()));
    if (inputCombo.getSelectedItemIndex() != index)
        inputCombo.setSelectedItemIndex (index, juce::dontSendNotification);
}

void VcabOneEditor::updateTabs()
{
    // オフの段のタブを暗くする
    for (size_t i = 0; i < tabs.size(); ++i)
    {
        const float alpha = stageOn[i]->load() >= 0.5f ? 1.0f : kOffAlpha;
        if (tabs[i]->getAlpha() != alpha)
            tabs[i]->setAlpha (alpha);
    }

    // 見えていない段のメーターは、画面が読まないので捨てておく（溜まった古い値が、切り替えたときに出ないように）
    if (! tonePage.isVisible())
        proc.tone.meters().cutPeakDb.store (0.0f);
    if (! levelPage.isVisible())
    {
        vcab::level::MeterFrame f;
        while (proc.level.meters().pop (f)) {}
    }

    // 遅延
    const double fs = proc.sampleRate() > 0.0 ? proc.sampleRate() : 48000.0;
    const auto text = utf8 ("遅延 ") + juce::String (proc.latency() * 1000.0 / fs, 1) + " ms";
    if (text != latencyText)
    {
        latencyText = text;
        repaint (latencyArea);
    }
}

void VcabOneEditor::timerCallback()
{
    // 最小化している間は、段の画面とグラフのタイマーを止め、ここも戻したかを見るだけにする（負荷を減らす）
    const bool nowMinimised = minimised (*this);
    if (nowMinimised != paused)
    {
        paused = nowMinimised;
        for (auto* page : pages)
            page->setPaused (paused);
        startTimerHz (paused ? kPausedTimerHz : kTimerHz);
    }
    if (paused)
        return;
    updateInputCombo();
    updateTabs();
    updateMonitorCombo();
    if (recordDoneTicks > 0 && --recordDoneTicks == 0)
        recordButton.setButtonText (utf8 ("録音の保存"));
}
