#include "TonePage.h"

using namespace editor;

namespace
{
constexpr int kRow = 30;         // 操作の帯の 1 行
constexpr int kLabelInset = 5;   // Label の文字の左の余白（JUCE の標準）
constexpr int kLabelGap = 10;    // 名前と部品の隙間
// チェックボックスの、文字より左の幅（LookAndFeel の drawToggleButton: 左の余白 4 ＋ 箱 ＋ 隙間）
constexpr int kToggleBox = 4 + static_cast<int> (VCLookAndFeel::kMinFontSize * 1.1f) + 6;

using vcab::tone::P;

// EQ の 5 列（ローカット、低域、中域、高域、ハイカット）の、行ごとのパラメータ（count は空き）。
// 低域・中域・高域の最後の行は、シェルフなら傾き、ベルなら幅（同じ所に置き、形で出す方を替える）
constexpr int kEqRows = 4;
const P kEqGrid[5][kEqRows] = {
    { P::count, P::count, P::lowCutFreq, P::lowCutSlope },
    { P::lowShape, P::lowGain, P::lowFreq, P::lowSlope },
    { P::midShape, P::midGain, P::midFreq, P::midSlope },
    { P::highShape, P::highGain, P::highFreq, P::highSlope },
    { P::count, P::count, P::highCutFreq, P::highCutSlope },
};
const P kEqWidth[5] = { P::count, P::lowWidth, P::midWidth, P::highWidth, P::count };
const char* const kEqRowNames[kEqRows] = { "形", "増減", "周波数", "傾き・幅" };
const char* const kEqRowHelp[kEqRows] = {
    "低域・中域・高域の形（ベル、ローシェルフ、ハイシェルフ）。",
    "低域・中域・高域を上げ下げする量（±6dB）。",
    "それぞれの帯域の位置。グラフの点を左右にドラッグしても動かせます。",
    "カットとシェルフは傾き（6 / 12 / 24dB/oct）、ベルは幅（オクターブ）。",
};
} // namespace

TonePage::Control& TonePage::add (vcab::tone::P id, bool withLabel)
{
    const auto& info = vcab::tone::paramInfo (id);
    auto& apvts = proc.state();
    const auto key = proc.key (info.key);
    auto c = std::make_unique<Control>();
    c->id = id;
    const auto help = utf8 (info.help);
    if (withLabel)
    {
        c->label.setText (utf8 (info.name), juce::dontSendNotification);
        c->label.setColour (juce::Label::textColourId, kText);
        c->label.setTooltip (help);
        addAndMakeVisible (c->label);
    }
    switch (info.type)
    {
        case vcab::tone::ParamType::choice:
            c->combo = std::make_unique<juce::ComboBox>();
            for (size_t i = 0; i < info.choices.size(); ++i)
                c->combo->addItem (utf8 (info.choices[i]), static_cast<int> (i) + 1);
            c->combo->setTooltip (help);
            addAndMakeVisible (*c->combo);
            c->comboAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, key, *c->combo);
            break;
        case vcab::tone::ParamType::toggle:
            c->toggle = std::make_unique<juce::ToggleButton> (utf8 (info.name));
            c->toggle->setTooltip (help);
            addAndMakeVisible (*c->toggle);
            c->buttonAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, key, *c->toggle);
            break;
        case vcab::tone::ParamType::real:
            c->slider = std::make_unique<LimitedSlider>();
            c->slider->setTooltip (help);
            addAndMakeVisible (*c->slider);
            c->sliderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, key, *c->slider);
            break;
    }
    controls.push_back (std::move (c));
    return *controls.back();
}

TonePage::TonePage (ToneFace& p)
    : StagePage (vcab::one::Stage::tone, p.state(), [&p] { p.resetParameters(); }), proc (p), graphView (p)
{
    // EQ の帯
    for (int r = 0; r < kEqRows; ++r)
    {
        eqRowLabels[r].setText (utf8 (kEqRowNames[r]), juce::dontSendNotification);
        eqRowLabels[r].setColour (juce::Label::textColourId, kDim);
        eqRowLabels[r].setTooltip (utf8 (kEqRowHelp[r]));
        addAndMakeVisible (eqRowLabels[r]);
    }
    add (P::lowCutOn, false);
    add (P::highCutOn, false);
    const P titled[3] = { P::lowGain, P::midGain, P::highGain };
    for (int k = 0; k < 3; ++k)
    {
        eqTitles[k].setText (utf8 (vcab::tone::paramInfo (titled[k]).name), juce::dontSendNotification);
        eqTitles[k].setColour (juce::Label::textColourId, kText);
        eqTitles[k].setTooltip (utf8 (vcab::tone::paramInfo (titled[k]).help));
        eqTitles[k].setJustificationType (juce::Justification::centred);
        addAndMakeVisible (eqTitles[k]);
    }
    for (const auto& column : kEqGrid)
        for (auto id : column)
            if (id != P::count)
                add (id, false);
    for (auto id : kEqWidth)
        if (id != P::count)
            add (id, false);

    // ディエッサーの帯
    add (P::deessOn, false);
    for (auto id : { P::deessSplit, P::deessSensitivity, P::deessMaxCut, P::deessLow, P::deessHigh })
        add (id, true);
    // 判定の下端 < 境目 < 判定の上端（範囲から、ぶつかりうるのは境目と上端だけ）
    control (P::deessSplit)->slider->limit = [this] (double v)
    { return std::min (v, static_cast<double> (proc.value (P::deessHigh) / vcab::tone::kDeessMinRatio)); };
    control (P::deessHigh)->slider->limit = [this] (double v)
    { return std::max (v, static_cast<double> (proc.value (P::deessSplit) * vcab::tone::kDeessMinRatio)); };

    listenButton.setButtonText (utf8 ("削った音だけを聞く"));
    listenButton.setTooltip (utf8 ("ディエッサーが削った音だけを出します（何を削っているかを耳で確かめるため）。"
                                   "母音まで聞こえたら、削りすぎです（感度を上げるか、最大の削り量を下げます）。設定には保存しません。\n"
                                   "レベルの段を通さずに出します。デノイズの「抑制ノイズ試聴」とは同時に使えません（片方を入れると、もう片方は切れます）。"));
    listenButton.setToggleState (proc.listenRemoved(), juce::dontSendNotification);
    listenButton.onClick = [this] { proc.setListenRemoved (listenButton.getToggleState()); };
    addAndMakeVisible (listenButton);

    meter.setTooltip (utf8 ("いまディエッサーが削っている量（境目より上を下げる量）。"));
    addAndMakeVisible (meter);

    addChildComponent (graphView); // 段の画面が見えたときに出す（StagePage::updateRunning）

    // EQ とディエッサーの切り替え
    for (auto id : { P::deessOn, P::deessSplit, P::deessSensitivity, P::deessMaxCut, P::deessLow, P::deessHigh })
    {
        auto* c = control (id);
        for (juce::Component* comp : { static_cast<juce::Component*> (c->slider.get()), static_cast<juce::Component*> (c->toggle.get()),
                                       static_cast<juce::Component*> (&c->label) })
            if (comp != nullptr && comp->getParentComponent() == this)
                deessParts.push_back (comp);
    }
    deessParts.push_back (&listenButton);
    deessParts.push_back (&meter);
    deessButton.setButtonText (utf8 ("ディエッサー"));
    deessButton.setTooltip (utf8 ("押すと、EQ の代わりにディエッサーの設定を出します。もう一度押すと EQ に戻します。"));
    deessButton.setClickingTogglesState (true);
    deessButton.setToggleState (proc.showDeess, juce::dontSendNotification);
    deessButton.onClick = [this]
    {
        proc.showDeess = deessButton.getToggleState();
        showPanel();
    };
    addAndMakeVisible (deessButton);
    showPanel();
}

bool TonePage::isEqPart (juce::Component* c) const
{
    if (c == &graphView || c == &deessButton || c == &resetButton || c == &onButton)
        return false;
    return std::find (deessParts.begin(), deessParts.end(), c) == deessParts.end();
}

void TonePage::showPanel()
{
    const bool deess = proc.showDeess;
    for (auto* c : deessParts)
        c->setVisible (deess);
    for (auto* c : getChildren())
        if (isEqPart (c))
            c->setVisible (! deess);
    tick(); // 低域・中域・高域の最後の行（形で傾きか幅か）を合わせ直す
    repaint();
}

TonePage::Control* TonePage::control (vcab::tone::P id)
{
    for (auto& c : controls)
        if (c->id == id)
            return c.get();
    return nullptr;
}

void TonePage::CutMeter::paint (juce::Graphics& g)
{
    // 左: サ行の検出のランプと「削り量」。バーは、上の「最大の削り量」のつまみと同じ位置・大きさ
    auto r = getLocalBounds().toFloat();
    const float maxDb = vcab::tone::paramInfo (P::deessMaxCut).maxValue;
    const float cut = graph.displayCutDb();
    g.setFont (juce::FontOptions (kFont));
    auto labelBox = r.removeFromLeft (static_cast<float> (labelWidth));
    const auto lamp = juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ labelBox.getX() + kLabelInset + 5.0f, labelBox.getCentreY() });
    g.setColour (graph.sibilantLit() ? kSibilantColour : kSibilantColour.withAlpha (0.18f));
    g.fillEllipse (lamp);
    g.setColour (kText);
    g.drawText (utf8 ("削り量"), labelBox.withTrimmedLeft (lamp.getRight() + 6.0f - labelBox.getX()), juce::Justification::centredLeft);
    g.setColour (kGraph);
    g.fillRect (r);
    g.setColour (kCutColour);
    g.fillRect (r.withWidth (r.getWidth() * juce::jlimit (0.0f, 1.0f, cut / maxDb)));
    g.setColour (kText);
    g.drawText (juce::String (cut, 1) + " dB", r, juce::Justification::centred);
}

void TonePage::paint (juce::Graphics& g)
{
    StagePage::paint (g);
    g.setColour (kPanel);
    g.fillRoundedRectangle (panelArea.toFloat(), 4.0f);
}

void TonePage::resized()
{
    auto r = getLocalBounds().reduced (kMargin, 0);
    {
        auto h = layoutHeader (r);
        deessButton.setBounds (h.removeFromRight (kButtonWidth));
    }
    const juce::Font font { juce::FontOptions (kFont) };
    auto textWidth = [&font] (const juce::String& t) { return juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, t)); };

    // EQ の帯: 見出しの行 ＋ 4 行（形、増減、周波数、傾き・幅）× 5 列
    panelArea = r.removeFromTop (kRow * (kEqRows + 1) + 12);
    {
        auto s = panelArea.reduced (8, 6);
        int rowLabelW = 0;
        for (auto& l : eqRowLabels)
            rowLabelW = std::max (rowLabelW, textWidth (l.getText()));
        rowLabelW += kLabelInset + kLabelGap;
        auto labels = s.removeFromLeft (rowLabelW);
        labels.removeFromTop (kRow);
        for (auto& l : eqRowLabels)
            l.setBounds (labels.removeFromTop (kRow));

        const int gap = 8;
        const int colW = (s.getWidth() - gap * 4) / 5;
        for (int c = 0; c < 5; ++c)
        {
            auto col = s.removeFromLeft (colW);
            s.removeFromLeft (gap);
            // 見出しは列の真ん中にそろえる（カットはチェックボックスの箱と文字をまとめて真ん中に）
            auto title = col.removeFromTop (kRow).reduced (0, 3);
            if (c == 0 || c == 4)
            {
                auto* t = control (c == 0 ? P::lowCutOn : P::highCutOn)->toggle.get();
                const int w = juce::jmin (title.getWidth(), kToggleBox + textWidth (t->getButtonText()) + 4);
                t->setBounds (title.withSizeKeepingCentre (w, title.getHeight()));
            }
            else
                eqTitles[c - 1].setBounds (title);
            for (int row = 0; row < kEqRows; ++row)
            {
                auto cell = col.removeFromTop (kRow).reduced (0, 3);
                if (row == kEqRows - 1 && kEqWidth[c] != P::count)
                    control (kEqWidth[c])->slider->setBounds (cell);
                const auto id = kEqGrid[c][row];
                if (id == P::count)
                    continue;
                auto* ctl = control (id);
                if (ctl->slider != nullptr)
                    ctl->slider->setBounds (cell);
                else
                    ctl->combo->setBounds (cell);
            }
        }
    }

    // ディエッサー（2 行。EQ の帯と同じ場所の、上下の真ん中）: オン/オフ・削った音だけを聞く ｜ 境目・判定の下端 ｜ 感度・判定の上端 ｜ 最大の削り量・メーター
    {
        auto s = panelArea.reduced (8, 6);
        s = s.withSizeKeepingCentre (s.getWidth(), kRow * 2);
        auto col0 = s.removeFromLeft (180);
        control (P::deessOn)->toggle->setBounds (col0.removeFromTop (kRow).reduced (0, 3));
        listenButton.setBounds (col0.removeFromTop (kRow).reduced (0, 3));
        s.removeFromLeft (8);

        auto labelW = [&] (std::initializer_list<P> ids)
        {
            int w = 0;
            for (auto id : ids)
                w = std::max (w, textWidth (control (id)->label.getText()));
            return w + kLabelInset + kLabelGap;
        };
        const int gap = 14;
        const int colW = (s.getWidth() - gap * 2) / 3;
        auto place = [this] (P id, juce::Rectangle<int> line, int lw)
        {
            auto* c = control (id);
            line = line.reduced (0, 3);
            c->label.setBounds (line.removeFromLeft (lw));
            c->slider->setBounds (line);
        };
        auto col1 = s.removeFromLeft (colW);
        s.removeFromLeft (gap);
        auto col2 = s.removeFromLeft (colW);
        s.removeFromLeft (gap);
        auto col3 = s;
        const int l1 = labelW ({ P::deessSplit, P::deessLow });
        const int l2 = labelW ({ P::deessSensitivity, P::deessHigh });
        place (P::deessSplit, col1.removeFromTop (kRow), l1);
        place (P::deessLow, col1.removeFromTop (kRow), l1);
        place (P::deessSensitivity, col2.removeFromTop (kRow), l2);
        place (P::deessHigh, col2.removeFromTop (kRow), l2);
        const int l3 = labelW ({ P::deessMaxCut });
        place (P::deessMaxCut, col3.removeFromTop (kRow), l3);
        meter.labelWidth = l3;
        meter.setBounds (col3.removeFromTop (kRow).reduced (0, 3));
    }

    // グラフ（残り全部）
    r.removeFromTop (6);
    graphView.setBounds (r.removeFromTop (r.getHeight() - kMargin));
}

void TonePage::tick()
{
    const auto s = proc.currentSettings();
    auto dim = [this] (P id, bool on)
    {
        if (auto* c = control (id))
        {
            for (juce::Component* comp : { static_cast<juce::Component*> (c->slider.get()), static_cast<juce::Component*> (c->combo.get()),
                                           static_cast<juce::Component*> (&c->label) })
                if (comp != nullptr)
                    comp->setAlpha (on ? 1.0f : 0.45f);
        }
    };
    // オフにした帯域の部品は薄くする（操作はできる）
    dim (P::lowCutFreq, s.eq.lowCutOn);
    dim (P::lowCutSlope, s.eq.lowCutOn);
    dim (P::highCutFreq, s.eq.highCutOn);
    dim (P::highCutSlope, s.eq.highCutOn);
    // 低域・中域・高域の最後の行: シェルフなら傾き、ベルなら幅
    const std::pair<vcab::tone::Shape, int> shapes[] = { { s.eq.lowShape, 1 }, { s.eq.midShape, 2 }, { s.eq.highShape, 3 } };
    for (auto [shape, c] : shapes)
    {
        const bool bell = shape == vcab::tone::Shape::bell;
        control (kEqGrid[c][kEqRows - 1])->combo->setVisible (! proc.showDeess && ! bell);
        control (kEqWidth[c])->slider->setVisible (! proc.showDeess && bell);
    }
    for (auto id : { P::deessSplit, P::deessSensitivity, P::deessMaxCut, P::deessLow, P::deessHigh })
        dim (id, s.deess.on);
    // 段がオフのとき、削った音だけを聞くは効かない
    listenButton.setEnabled (! s.bypass && s.deess.on);
    // デノイズの抑制ノイズ試聴を入れると切れるので、表示をそろえる
    if (listenButton.getToggleState() != proc.listenRemoved())
        listenButton.setToggleState (proc.listenRemoved(), juce::dontSendNotification);
    meter.repaint();
}
