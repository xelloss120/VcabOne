#include "DenoisePage.h"

using namespace editor;

namespace
{

constexpr int kStripRow = 30;
constexpr int kPanelRow = 27; // 詳細の枠の 1 行

// つまみに刻みを付ける（パラメータ自体は刻みなしでホストに伝えているため、画面の側でだけ付ける）
void withStep (juce::Slider& slider, vcab::denoise::P id)
{
    const auto& s = vcab::denoise::spec (id);
    if (s.step <= 0)
        return;
    auto range = slider.getNormalisableRange();
    range.interval = s.step;
    slider.setNormalisableRange (range);
}

using vcab::denoise::P;

const std::vector<vcab::denoise::P> kReductionDetails { P::strength, P::attackMs, P::releaseMs, P::onsetProtect };
const std::vector<vcab::denoise::P> kNoiseDetails { P::rnnThreshold, P::showNoiseEstimate };
const std::vector<vcab::denoise::P> kTonalDetails { P::tonalSensitivity, P::tonalCount, P::tonalMaxDepth, P::tonalActivateSec };

// 学習ボタンの説明（後ろに今の状態を足して出す）
constexpr const char* kLearnTip = "押してから、もう一度押すまでのノイズを覚えます。その間は静かにしていて下さい（押してから約 1 秒は覚えずに待ちます）。"
                                  "ノイズ推定が「学習固定」のときに、覚えた値で抑制します。";

// ラベルの見た目（文字の大きさと色）をそろえる
void styleLabel (juce::Label& l)
{
    l.setFont (juce::FontOptions (kFont));
    l.setColour (juce::Label::textColourId, kText);
    l.setMinimumHorizontalScale (1.0f);
}

bool inDetails (vcab::denoise::P id)
{
    for (const auto* list : { &kReductionDetails, &kNoiseDetails, &kTonalDetails })
        for (auto x : *list)
            if (x == id)
                return true;
    return false;
}

} // namespace

void DetailsPanel::paint (juce::Graphics& g)
{
    g.fillAll (kPanel.withAlpha (0.97f));
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.drawRect (getLocalBounds(), 1);
    for (const auto& b : boxes)
    {
        g.setColour (kBox);
        g.fillRoundedRectangle (b.bounds.toFloat(), 5.0f);
        g.setColour (kText);
        g.setFont (juce::FontOptions (kFont, juce::Font::bold));
        g.drawText (b.title, b.bounds.reduced (8, 3).removeFromTop (kPanelRow), juce::Justification::centredLeft);
    }
}

DenoisePage::DenoisePage (DenoiseFace& f)
    : StagePage (vcab::one::Stage::denoise, f.state(), [&f] { f.resetParameters(); }), face (f), monitor (f)
{
    addChildComponent (monitor); // 段の画面が見えたときに出す（StagePage::updateRunning）
    addChildComponent (details);

    for (const auto& s : vcab::denoise::paramSpecs())
        if (! vcab::one::isMerged (vcab::one::Stage::denoise, static_cast<int> (s.id)))
            addRow (s.id, inDetails (s.id) ? static_cast<juce::Component&> (details) : static_cast<juce::Component&> (*this));

    auto setupButton = [] (juce::TextButton& b, const char* text, const char* tip, juce::Component& parent)
    {
        b.setButtonText (utf8 (text));
        b.setTooltip (utf8 (tip));
        parent.addAndMakeVisible (b);
    };

    setupButton (detailsButton, "詳細", "強度や時間、ノイズ推定、狭帯域ノイズの細かい設定を、スペクトルの上に開きます。もう一度押すと閉じます。", *this);
    detailsButton.setClickingTogglesState (true);
    detailsButton.onClick = [this] { setDetailsOpen (detailsButton.getToggleState()); };

    setupButton (learnButton, "学習開始", kLearnTip, *this);
    learnButton.onClick = [this] { face.requestLearning (! face.meters().learning.load()); };
    setupButton (clearLearnedButton, "学習ノイズ削除", "覚えたノイズを消します。消した後、ノイズ推定が「学習固定」なら、学習し直すまで自動追従で抑制します。押すと確認が出ます。", details);
    clearLearnedButton.onClick = [this]
    {
        confirmThen ("学習ノイズ削除", "覚えたノイズを消します。よろしいですか？", "削除", [this] { face.requestClearLearned(); });
    };

    auto setupLabel = [] (juce::Label& l, juce::Component& parent, const char* text, const char* tip)
    {
        styleLabel (l);
        if (text != nullptr)
            l.setText (utf8 (text), juce::dontSendNotification);
        l.setTooltip (utf8 (tip));
        parent.addAndMakeVisible (l);
    };
    setupLabel (learnStatus, details, nullptr, "学習の状態。");
    setupLabel (reductionLabel, *this, "抑制量上限", vcab::denoise::paramDescription (P::maxReduction));
    setupLabel (estimateLabel, *this, "ノイズ推定", vcab::denoise::paramDescription (P::noiseMode));

    // 操作部の行は、いつも出す（ふだんの画面に出す主な項目）
    for (auto id : { P::noiseOnly, P::maxReduction, P::noiseMode, P::tonalOn })
        row (id).setVisible (true);
    row (P::maxReduction).label->setVisible (false); // 名前は reductionLabel で出す
    row (P::noiseMode).label->setVisible (false);    // 名前は estimateLabel で出す
    // 詳細の枠の項目は、枠と一緒に出し入れする（枠の子なので、ここではいつも見せておく）
    for (auto& r : rows)
        if (inDetails (r->id))
            r->setVisible (true);
}

ParamRow& DenoisePage::addRow (vcab::denoise::P id, juce::Component& parent)
{
    const auto& s = vcab::denoise::spec (id);
    auto r = std::make_unique<ParamRow>();
    r->id = id;
    const auto text = utf8 (s.name);
    const auto description = utf8 (vcab::denoise::paramDescription (id));

    r->label = std::make_unique<juce::Label> (juce::String(), text);
    r->label->setTooltip (description);
    styleLabel (*r->label);
    parent.addChildComponent (*r->label);

    auto& apvts = face.state();
    const auto key = face.key (s.key);
    switch (s.type)
    {
        case vcab::denoise::ParamType::floating:
            // 狭い所に置くので、スライダーと値を 1 本のバーにまとめる（バー全体をドラッグして値を変え、値はバーの中に出す）
            r->slider = std::make_unique<juce::Slider> (juce::Slider::LinearBar, juce::Slider::TextBoxLeft);
            r->slider->setTooltip (description);
            parent.addChildComponent (*r->slider);
            r->sliderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, key, *r->slider);
            withStep (*r->slider, id);
            break;
        case vcab::denoise::ParamType::toggle:
            r->inlineToggle = true; // 名前はスイッチの横に書く
            r->toggle = std::make_unique<juce::ToggleButton> (text);
            r->toggle->setTooltip (description);
            parent.addChildComponent (*r->toggle);
            r->buttonAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, key, *r->toggle);
            break;
        case vcab::denoise::ParamType::choice:
            r->combo = std::make_unique<juce::ComboBox>();
            for (int index = 0; index < static_cast<int> (s.choices.size()); ++index)
                r->combo->addItem (utf8 (s.choices[static_cast<size_t> (index)]), index + 1);
            r->comboAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, key, *r->combo);
            r->combo->setTooltip (description);
            r->baseTooltip = description;
            parent.addChildComponent (*r->combo);
            break;
    }
    rows.push_back (std::move (r));
    return *rows.back();
}

ParamRow& DenoisePage::row (vcab::denoise::P id)
{
    for (auto& r : rows)
        if (r->id == id)
            return *r;
    jassertfalse;
    return *rows.front();
}

void DenoisePage::resized()
{
    auto r = getLocalBounds().reduced (kMargin, 0);

    // 一番上の行: 段の名前、（右から）設定値初期化、詳細
    {
        auto h = layoutHeader (r);
        detailsButton.setBounds (h.removeFromRight (kButtonWidth));
    }

    // 操作部（2 行）: メーター（縦に 3 本） ｜ 抑制量上限・ノイズ推定 ｜ 抑制ノイズ試聴・狭帯域抑制
    stripArea = r.removeFromTop (kStripRow * 2 + 14);
    {
        auto s = stripArea.reduced (6, 4);
        auto checks = s.removeFromRight (136);
        s.removeFromRight (10);
        meterArea = s.removeFromLeft ((s.getWidth() - 10) * 2 / 5);
        s.removeFromLeft (10);
        auto col2 = s.withSizeKeepingCentre (s.getWidth(), kStripRow * 2);

        auto checkRows = checks.withSizeKeepingCentre (checks.getWidth(), kStripRow * 2);
        row (P::noiseOnly).toggle->setBounds (checkRows.removeFromTop (kStripRow));
        row (P::tonalOn).toggle->setBounds (checkRows);
        auto line = col2.removeFromTop (kStripRow);
        reductionLabel.setBounds (line.removeFromLeft (100));
        row (P::maxReduction).slider->setBounds (line.reduced (0, 3));
        // ノイズ推定の選択欄と学習のボタンは、上の抑制量上限のバーを半分ずつに分けた幅にそろえる
        line = col2.removeFromTop (kStripRow);
        estimateLabel.setBounds (line.removeFromLeft (100));
        const int half = (line.getWidth() - 6) / 2;
        row (P::noiseMode).combo->setBounds (line.removeFromLeft (half).reduced (0, 2));
        learnButton.setBounds (line.removeFromRight (half).reduced (0, 2));
    }

    // スペクトル（残り全部）。詳細の枠は、同じ場所に重ねる
    r.removeFromTop (6);
    auto spectrum = r.removeFromTop (r.getHeight() - kMargin);
    monitor.setBounds (spectrum);
    details.setBounds (spectrum);
    layoutDetails();
    repaint();
}

juce::Rectangle<int> DenoisePage::layoutDetailBox (juce::Rectangle<int> area, const char* title, const std::vector<vcab::denoise::P>& ids, int extraRows, int labelWidth)
{
    const int height = kPanelRow + static_cast<int> (ids.size() + static_cast<size_t> (extraRows)) * kPanelRow + 10;
    auto box = area.removeFromTop (height);
    details.boxes.push_back ({ box, utf8 (title) });
    auto inner = box.reduced (8, 5);
    inner.removeFromTop (kPanelRow);
    for (auto id : ids)
    {
        auto& r = row (id);
        auto line = inner.removeFromTop (kPanelRow);
        if (r.inlineToggle)
        {
            r.control()->setBounds (line.reduced (0, 1));
            continue;
        }
        r.label->setBounds (line.removeFromLeft (labelWidth));
        r.control()->setBounds (line.reduced (0, 2));
    }
    return inner;
}

void DenoisePage::layoutDetails()
{
    details.boxes.clear();
    auto area = details.getLocalBounds().reduced (6);
    auto col1 = area.removeFromLeft (232);
    area.removeFromLeft (6);
    auto col2 = area.removeFromLeft (232);
    area.removeFromLeft (6);
    auto col3 = area;

    layoutDetailBox (col1, "抑制", kReductionDetails, 0, 82);
    {
        auto extra = layoutDetailBox (col2, "ノイズ推定", kNoiseDetails, 2, 122);
        clearLearnedButton.setBounds (extra.removeFromTop (kPanelRow).reduced (0, 2).withWidth (110));
        learnStatus.setBounds (extra.removeFromTop (kPanelRow));
    }
    layoutDetailBox (col3, "狭帯域", kTonalDetails, 0, 150);
    details.repaint();
}

void DenoisePage::setDetailsOpen (bool open)
{
    detailsButton.setToggleState (open, juce::dontSendNotification);
    details.setVisible (open);
    if (open)
        details.toFront (false);
}

void DenoisePage::paint (juce::Graphics& g)
{
    StagePage::paint (g);
    g.setColour (kPanel);
    g.fillRoundedRectangle (stripArea.toFloat(), 5.0f);
    drawMeters (g);
}

void DenoisePage::drawMeters (juce::Graphics& g)
{
    auto& m = face.meters();
    g.setFont (juce::FontOptions (kFont));
    // 入力・出力（-80〜0 dBFS）と、抑制している量（0〜30dB）の小さなバー（縦に 3 本）
    auto area = meterArea;
    const int rowHeight = area.getHeight() / 3;
    auto bar = [&] (const char* name, float value, float lo, float hi, juce::Colour c)
    {
        auto part = area.removeFromTop (rowHeight);
        g.setColour (kText);
        g.drawText (utf8 (name), part.removeFromLeft (20), juce::Justification::centredLeft);
        auto track = part.withSizeKeepingCentre (part.getWidth(), 6);
        g.setColour (kGraph);
        g.fillRect (track);
        const float t = juce::jlimit (0.0f, 1.0f, (value - lo) / (hi - lo));
        g.setColour (c);
        g.fillRect (track.toFloat().withWidth (static_cast<float> (track.getWidth()) * t));
    };
    bar ("入", m.inputDb.load(), -80.0f, 0.0f, kInputColour);
    bar ("出", m.outputDb.load(), -80.0f, 0.0f, kOutputColour);
    bar ("抑", m.reductionDb.load(), 0.0f, 30.0f, kGainColour);
}

void DenoisePage::updateEnabled()
{
    const auto p = face.currentParams();
    for (auto& r : rows)
        r->setEnabled (vcab::denoise::paramEnabled (r->id, p));
}

void DenoisePage::updateStatus()
{
    auto& m = face.meters();
    const auto p = face.currentParams();
    const bool learning = m.learning.load();
    if (learning != shownLearning)
    {
        shownLearning = learning;
        learnButton.setButtonText (utf8 (learning ? "学習終了" : "学習開始"));
        learnButton.setColour (juce::TextButton::buttonColourId, learning ? juce::Colour (0xff803030) : getLookAndFeel().findColour (juce::TextButton::buttonColourId));
    }
    const bool learnedMode = p.learnedMode();
    juce::String text;
    if (learning)
        text = utf8 ("学習中");
    else if (m.learned.load())
        text = utf8 (learnedMode ? "学習ノイズで抑制中" : "学習済み");
    else
        text = utf8 (learnedMode ? "未学習（自動追従で抑制）" : "未学習");
    if (text != shownStatus)
    {
        shownStatus = text;
        learnStatus.setText (text, juce::dontSendNotification);
        learnButton.setTooltip (utf8 (kLearnTip) + utf8 ("今の状態: ") + text);
    }
}

void DenoisePage::updateChoiceTooltips()
{
    for (auto& r : rows)
    {
        if (r->combo == nullptr)
            continue;
        const int index = r->combo->getSelectedId() - 1;
        if (index == r->tooltipIndex)
            continue;
        r->tooltipIndex = index;
        auto text = r->baseTooltip;
        const auto& choices = vcab::denoise::spec (r->id).choices;
        if (const char* d = vcab::denoise::choiceDescription (r->id, index); d != nullptr && index < static_cast<int> (choices.size()))
            text << "\n" << utf8 ("「") << utf8 (choices[static_cast<size_t> (index)]) << utf8 ("」") << utf8 (d);
        r->combo->setTooltip (text);
        r->label->setTooltip (text);
        if (r->id == P::noiseMode)
            estimateLabel.setTooltip (text);
    }
}

void DenoisePage::tick()
{
    updateEnabled();
    updateStatus();
    updateChoiceTooltips();
    monitor.update();
    repaint (meterArea);
}
