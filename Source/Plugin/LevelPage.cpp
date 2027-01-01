#include "LevelPage.h"

using namespace editor;

namespace
{
constexpr int kRow = 30;              // 操作の帯の 1 行
constexpr int kLabelInset = 5;        // Label の文字の左の余白（JUCE の標準）
constexpr int kLabelGap = 8;          // 名前と部品の隙間
constexpr int kStageWidth = 118;      // 段の名前（オン/オフ）の列
constexpr int kLookaheadWidth = 84;   // リミッターの「先読み」
constexpr int kPanelGap = 6;
constexpr int kColumnGap = 14;

using vcab::level::P;

// 段ごとのつまみの並び（列ごとに上から。count は空き）
const P kGateGrid[3][2] = { { P::gateThreshold, P::gateHysteresis }, { P::gateAttack, P::gateHold }, { P::gateRelease, P::count } };
const P kCompGrid[3][2] = { { P::compThreshold, P::compRatio }, { P::compAttack, P::compKnee }, { P::compRelease, P::count } };
const P kReverbGrid[3][2] = { { P::reverbLevel, P::count }, { P::reverbTime, P::reverbPredelay }, { P::reverbHighCut, P::reverbLowCut } };

// ツールチップの説明。単体の表のものを使うが、単体と話が変わるものだけ One で書き直す
const char* helpFor (const vcab::level::ParamInfo& info)
{
    if (info.id == P::limiterLookahead)
        return "オンなら音を 1ms 遅らせ、山の手前からなめらかに下げます。\n"
               "オフなら全体の遅延が 1ms 減ります。代わりに、山が来た瞬間に一気に下げるので、強くかかると歪みやすく、"
               "点と点の間の山（ISP）は上限を少し越えることがあります。\n"
               "切り替えると遅延が変わるので、ホストによっては音が一瞬途切れます。ゲートの先読み（ボイチェンが「遅延 標準」の間は、いつも効いています）とは別のものです。";
    return info.help;
}
} // namespace

LevelPage::Control& LevelPage::add (vcab::level::P id, bool withLabel)
{
    const auto& info = vcab::level::paramInfo (id);
    auto& apvts = proc.state();
    const auto key = proc.key (info.key);
    auto c = std::make_unique<Control>();
    c->id = id;
    const auto help = utf8 (helpFor (info));
    if (withLabel)
    {
        c->label.setText (utf8 (info.name), juce::dontSendNotification);
        c->label.setColour (juce::Label::textColourId, kText);
        c->label.setTooltip (help);
        addAndMakeVisible (c->label);
    }
    switch (info.type)
    {
        case vcab::level::ParamType::choice:
            c->combo = std::make_unique<juce::ComboBox>();
            for (size_t i = 0; i < info.choices.size(); ++i)
                c->combo->addItem (utf8 (info.choices[i]), static_cast<int> (i) + 1);
            c->combo->setTooltip (help);
            addAndMakeVisible (*c->combo);
            c->comboAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, key, *c->combo);
            break;
        case vcab::level::ParamType::toggle:
            c->toggle = std::make_unique<juce::ToggleButton> (utf8 (info.name));
            c->toggle->setTooltip (help);
            addAndMakeVisible (*c->toggle);
            c->buttonAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, key, *c->toggle);
            break;
        case vcab::level::ParamType::real:
            c->slider = std::make_unique<juce::Slider> (juce::Slider::LinearBar, juce::Slider::TextBoxLeft);
            c->slider->setTooltip (help);
            addAndMakeVisible (*c->slider);
            c->sliderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, key, *c->slider);
            break;
    }
    controls.push_back (std::move (c));
    return *controls.back();
}

LevelPage::LevelPage (LevelFace& p)
    : StagePage (vcab::one::Stage::level, p.state(), [&p] { p.resetParameters(); }), proc (p), display (p)
{
    // 段（処理の順）
    add (P::gateOn, false);
    for (const auto& column : kGateGrid)
        for (auto id : column)
            if (id != P::count)
                add (id, true);
    add (P::compOn, false);
    for (const auto& column : kCompGrid)
        for (auto id : column)
            if (id != P::count)
                add (id, true);
    add (P::reverbOn, false);
    for (const auto& column : kReverbGrid)
        for (auto id : column)
            if (id != P::count)
                add (id, true);
    add (P::gainOn, false);
    add (P::gain, false); // 名前はオン/オフのチェックボックスと同じなので出さない
    add (P::limiterOn, false);
    add (P::limiterCeiling, true);
    add (P::limiterRelease, true);
    add (P::limiterLookahead, false);

    addChildComponent (display); // 段の画面が見えたときに出す（StagePage::updateRunning）
}

LevelPage::Control* LevelPage::control (vcab::level::P id)
{
    for (auto& c : controls)
        if (c->id == id)
            return c.get();
    return nullptr;
}

void LevelPage::paint (juce::Graphics& g)
{
    StagePage::paint (g);
    g.setColour (kPanel);
    for (auto a : { gateArea, compArea, reverbArea, gainArea, limiterArea })
        g.fillRoundedRectangle (a.toFloat(), 4.0f);
}

void LevelPage::resized()
{
    auto r = getLocalBounds().reduced (kMargin, 0);
    layoutHeader (r);
    const juce::Font font { juce::FontOptions (kFont) };
    auto textWidth = [&font] (const juce::String& t) { return juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, t)); };
    auto labelWidth = [&] (std::initializer_list<P> ids)
    {
        int w = 0;
        for (auto id : ids)
            if (id != P::count)
                w = std::max (w, textWidth (control (id)->label.getText()));
        return w + kLabelInset + kLabelGap;
    };
    // 名前（幅 lw。0 なら名前なし）とバーを 1 行に置く
    auto place = [this] (P id, juce::Rectangle<int> line, int lw)
    {
        if (id == P::count)
            return;
        auto* c = control (id);
        line = line.reduced (0, 3);
        if (lw > 0)
            c->label.setBounds (line.removeFromLeft (lw));
        c->slider->setBounds (line);
    };

    // 下から: ゲインとリミッターの帯（1 行）、リバーブの帯（2 行）、コンプの帯（2 行）、ゲートの帯（2 行）。残りがグラフ
    r.removeFromBottom (kMargin);
    auto lastRow = r.removeFromBottom (kRow + 12);
    r.removeFromBottom (kPanelGap);
    reverbArea = r.removeFromBottom (kRow * 2 + 12);
    r.removeFromBottom (kPanelGap);
    compArea = r.removeFromBottom (kRow * 2 + 12);
    r.removeFromBottom (kPanelGap);
    gateArea = r.removeFromBottom (kRow * 2 + 12);
    r.removeFromBottom (kPanelGap);
    display.setBounds (r);

    // ゲートとコンプとリバーブ: 左にオン/オフ、右に 3 列 × 2 行。名前の幅は列ごとに 3 つの帯でそろえ（列の位置が上下でそろう）、
    // バーの幅は 3 列で同じにする
    int lw[3];
    int labels = 0;
    for (int c = 0; c < 3; ++c)
    {
        lw[c] = std::max ({ labelWidth ({ kGateGrid[c][0], kGateGrid[c][1] }), labelWidth ({ kCompGrid[c][0], kCompGrid[c][1] }),
                            labelWidth ({ kReverbGrid[c][0], kReverbGrid[c][1] }) });
        labels += lw[c];
    }
    auto layoutGrid = [&] (juce::Rectangle<int> area, P onId, const P (&grid)[3][2])
    {
        auto s = area.reduced (8, 6);
        auto left = s.removeFromLeft (kStageWidth);
        control (onId)->toggle->setBounds (left.removeFromTop (kRow).reduced (0, 3));
        const int bar = (s.getWidth() - labels - kColumnGap * 2) / 3;
        for (int c = 0; c < 3; ++c)
        {
            auto col = s.removeFromLeft (lw[c] + bar);
            s.removeFromLeft (kColumnGap);
            place (grid[c][0], col.removeFromTop (kRow), lw[c]);
            place (grid[c][1], col.removeFromTop (kRow), lw[c]);
        }
    };
    layoutGrid (gateArea, P::gateOn, kGateGrid);
    layoutGrid (compArea, P::compOn, kCompGrid);
    layoutGrid (reverbArea, P::reverbOn, kReverbGrid);

    // ゲイン ｜ リミッター
    {
        gainArea = lastRow.removeFromLeft (lastRow.getWidth() * 3 / 10);
        lastRow.removeFromLeft (kPanelGap);
        limiterArea = lastRow;

        auto s = gainArea.reduced (8, 6);
        control (P::gainOn)->toggle->setBounds (s.removeFromLeft (kStageWidth).reduced (0, 3));
        place (P::gain, s, 0);

        auto t = limiterArea.reduced (8, 6);
        control (P::limiterOn)->toggle->setBounds (t.removeFromLeft (kStageWidth).reduced (0, 3));
        control (P::limiterLookahead)->toggle->setBounds (t.removeFromRight (kLookaheadWidth).reduced (0, 3));
        t.removeFromRight (kColumnGap);
        const int lw1 = labelWidth ({ P::limiterCeiling }), lw2 = labelWidth ({ P::limiterRelease });
        const int bar = (t.getWidth() - lw1 - lw2 - kColumnGap) / 2;
        place (P::limiterCeiling, t.removeFromLeft (lw1 + bar), lw1);
        t.removeFromLeft (kColumnGap);
        place (P::limiterRelease, t, lw2);
    }
}

void LevelPage::tick()
{
    const auto s = proc.currentSettings();
    auto dim = [this] (P id, bool on)
    {
        auto* c = control (id);
        if (c == nullptr)
            return;
        const float alpha = on ? 1.0f : 0.45f;
        c->label.setAlpha (alpha);
        if (c->slider != nullptr)
            c->slider->setAlpha (alpha);
        if (c->toggle != nullptr)
            c->toggle->setAlpha (alpha);
    };
    // オフにした段の部品は薄くする（操作はできる）
    for (const auto& column : kGateGrid)
        for (auto id : column)
            dim (id, s.gate.on);
    for (const auto& column : kCompGrid)
        for (auto id : column)
            dim (id, s.comp.on);
    for (const auto& column : kReverbGrid)
        for (auto id : column)
            dim (id, s.reverb.on);
    dim (P::gain, s.gain.on);
    for (auto id : { P::limiterCeiling, P::limiterRelease, P::limiterLookahead })
        dim (id, s.limiter.on);
}
