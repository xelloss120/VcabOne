#include "ShiftPage.h"

using namespace editor;

namespace
{
constexpr int kStripRow = 34;    // 操作の帯の 1 行
constexpr int kLabelInset = 5;   // Label の文字の左の余白（JUCE の標準）
constexpr int kLabelGap = 12;    // 名前と部品の隙間
constexpr int kTimerHz = 30;     // 画面の更新（「声に合わせる」は、この回数ごとに声の高さを 1 つ集める）

// 「声に合わせる」
constexpr double kFitSettleMs = 300.0;     // 探索下限を下げた直後は、処理の作り直しを待って集めない
constexpr double kFitTimeoutMs = 15000.0;  // この時間で声が足りなければやめる
constexpr double kFitMessageMs = 3000.0;   // 結果をボタンに出しておく時間
constexpr int kFitNeeded = 3 * kTimerHz;   // 有声の値を 3 秒分集めたら終わる
constexpr int kFitMinimum = 1 * kTimerHz;  // 時間切れのとき、これだけあれば使う
constexpr float kFitLowPct = 0.05f;        // 測った声の低い側（5% 点）から
constexpr float kFitMargin = 5.0f;         // この半音だけ下を探索下限にする

using vcab::shift::P;

constexpr int kButtonWidth = 120; // グラフの切り替えのボタンの幅
constexpr int kLatencyComboWidth = 118; // 遅延モードの選択欄（項目の文字に「遅延」が入っているので、名前の欄は出さない）

// 操作の帯に出すつまみ（F1〜F4 の差と位置は、グラフの点で操作する。動かし方・有声F4以降・無声F4以降は、グラフの中に出す）
const P kRows[] = { P::pitch, P::formant, P::unvoicedFormant, P::pitchMin, P::pitchMax };

// 遅延モードの説明。単体の表のものは、One ではリミッターの 1ms とゲートの先読みが関わって話が変わるので、One で書き直す
const char* const kLatencyHelp =
    "標準: 先の音を少し待ってから変換します（探索下限 80Hz で 35ms 遅れます）。声の出だしまできれいに変わります。\n"
    "0ms: 先読みをせずに変換します（ホストに報告する遅延のうち、ボイチェンの分が 0ms になります）。自分の声の返りが楽になりますが、"
    "声の出だしの約 20ms は元の声の高さが残り、ゲートの先読みも効かなくなります。\n"
    "0ms でも、リミッターの先読みの 1ms（レベルの段でオフにできます）と、フォルマントを動かす処理の約 2〜4ms（初期値）は遅れます。"
    "オーディオ機器の遅延は別にかかります。\n"
    "切り替えると、音が一瞬途切れます。";
} // namespace

ShiftPage::ShiftPage (ShiftFace& p)
    : StagePage (vcab::one::Stage::shift, p.state(), [&p] { p.resetParameters(); }), proc (p), spectrum (p)
{
    auto& apvts = proc.state();

    for (auto id : kRows)
    {
        const auto& info = vcab::shift::paramInfo (id);
        auto r = std::make_unique<Row>();
        r->id = id;
        r->label.setText (utf8 (info.name), juce::dontSendNotification);
        r->label.setColour (juce::Label::textColourId, kText);
        const auto help = utf8 (info.help);
        r->label.setTooltip (help);
        addAndMakeVisible (r->label);
        r->slider.setTooltip (help);
        addAndMakeVisible (r->slider);
        r->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, proc.key (info.key), r->slider);
        rows.push_back (std::move (r));
    }

    {
        const auto& info = vcab::shift::paramInfo (P::latencyMode);
        for (size_t i = 0; i < info.choices.size(); ++i)
            latencyCombo.addItem (utf8 (info.choices[i]), static_cast<int> (i) + 1);
        latencyCombo.setTooltip (utf8 (kLatencyHelp));
        addAndMakeVisible (latencyCombo);
        latencyAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, proc.key (info.key), latencyCombo);
    }

    // 段の設定値初期化の前に、「声に合わせる」を取りやめる（測っている間の探索下限を、初期値で上書きした後に戻さないように）
    resetButton.onClick = [this]
    {
        confirmThen ("設定値初期化",
                     "ボイチェンの設定を初期値に戻します。よろしいですか？\n（ほかの段、入力チャンネル、オーディオデバイスの設定は変わりません）",
                     "初期化", [this]
                     {
                         if (measuring)
                             finishMeasure (false);
                         proc.resetParameters();
                     });
    };

    fitButton.setButtonText (utf8 ("声に合わせる"));
    fitButton.setTooltip (utf8 ("押してから数秒、ふだんの声でしゃべると、探索下限をその声の低さに合わせます"
                                "（測った声の低い側から 5 半音下）。声が高い人ほど下限が上がり、遅延が減ります。探索上限は変えません。\n"
                                "測っている間は探索下限を 40Hz に下げるので、押したときと終わったときに音が一瞬途切れ、遅延も一時的に増えます。\n"
                                "測っている間にもう一度押すと、取りやめて元の値に戻します。"));
    fitButton.onClick = [this]
    {
        if (measuring)
            finishMeasure (false);
        else
            startMeasure();
    };
    addAndMakeVisible (fitButton);
    addChildComponent (spectrum); // 段の画面が見えたときに出す（StagePage::updateRunning）

    // グラフの表示の切り替え（上から 可変 / 追従 / EQ。spectrum の setView の番号は 2 / 0 / 1）
    {
        const int views[] = { 2, 0, 1 };
        const char* names[] = { "可変", "追従", "EQ" };
        const char* tips[] = {
            "グラフに、入力の声の高さに応じてピッチと有声フォルマントを変える曲線を出します。点はドラッグで動かし、何もないところの右クリックで足し、点の右クリックで消します。",
            "グラフに、フォルマントの動く量の線と F1〜F4 の点、動かし方・有声F4以降・無声F4以降を出します。",
            "グラフに、声に追従する EQ の線と点（基音・F1〜F4）を出します。" };
        for (size_t k = 0; k < viewButtons.size(); ++k)
        {
            auto& b = viewButtons[k];
            b.setButtonText (utf8 (names[k]));
            b.setTooltip (utf8 (tips[k]));
            b.setClickingTogglesState (true);
            b.setRadioGroupId (1);
            b.setColour (juce::TextButton::buttonOnColourId, kWarpColour.withAlpha (0.55f));
            b.setColour (juce::TextButton::textColourOnId, kText);
            b.setToggleState (spectrum.view() == views[k], juce::dontSendNotification);
            b.onClick = [this, &b, v = views[k]] { if (b.getToggleState()) spectrum.setView (v); };
            addAndMakeVisible (b);
        }
    }
}

ShiftPage::~ShiftPage()
{
    if (measuring)
        finishMeasure (false); // 画面を閉じたら、測る前の範囲に戻す
}

void ShiftPage::setParamValue (vcab::shift::P id, float v)
{
    auto* p = proc.param (id);
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 (v));
    p->endChangeGesture();
}

void ShiftPage::startMeasure()
{
    savedMin = proc.value (P::pitchMin);
    setParamValue (P::pitchMin, vcab::shift::paramInfo (P::pitchMin).minValue);
    f0Samples.clear();
    lastFrameCount = proc.status().voicingCount.load(); // 押す前のフレームを、新しいフレームとみなさないように
    measuring = true;
    measureStart = juce::Time::getMillisecondCounterHiRes();
    messageUntil = 0.0;
}

void ShiftPage::finishMeasure (bool apply)
{
    measuring = false;
    const int n = static_cast<int> (f0Samples.size());
    if (apply && n >= kFitMinimum)
    {
        std::sort (f0Samples.begin(), f0Samples.end());
        auto at = [&] (float q) { return f0Samples[static_cast<size_t> (juce::jlimit (0, n - 1, juce::roundToInt (q * static_cast<float> (n - 1))))]; };
        const auto& minInfo = vcab::shift::paramInfo (P::pitchMin);
        const float lo = juce::jlimit (minInfo.minValue, minInfo.maxValue, std::round (at (kFitLowPct) * std::exp2 (-kFitMargin / 12.0f)));
        setParamValue (P::pitchMin, lo);
        fitButton.setButtonText (utf8 ("探索下限を ") + juce::String (juce::roundToInt (lo)) + utf8 (" Hz にしました"));
    }
    else
    {
        setParamValue (P::pitchMin, savedMin);
        fitButton.setButtonText (apply ? utf8 ("声を拾えませんでした") : utf8 ("取りやめました"));
    }
    messageUntil = juce::Time::getMillisecondCounterHiRes() + kFitMessageMs;
}

void ShiftPage::updateMeasure()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (! measuring)
    {
        // 結果の文字を出し終えたら、ボタンの名前に戻す
        if (messageUntil > 0.0 && now >= messageUntil)
        {
            messageUntil = 0.0;
            fitButton.setButtonText (utf8 ("声に合わせる"));
        }
        return;
    }

    // 音の処理が進んでいるとき（フレームが増えたとき）だけ集める（止まっていると、最後の値が残るため）
    const double elapsed = now - measureStart;
    const auto& st = proc.status();
    const int64_t frames = st.voicingCount.load();
    const float f0 = st.f0.load();
    if (elapsed >= kFitSettleMs && frames != lastFrameCount && f0 > 0.0f)
        f0Samples.push_back (f0);
    lastFrameCount = frames;

    const int n = static_cast<int> (f0Samples.size());
    if (n >= kFitNeeded || elapsed >= kFitTimeoutMs)
        finishMeasure (true);
    else
        fitButton.setButtonText (utf8 ("しゃべってください ") + juce::String (static_cast<float> (n) / kTimerHz, 1)
                                 + " / " + juce::String (kFitNeeded / kTimerHz) + utf8 (" 秒"));
}

ShiftPage::Row* ShiftPage::row (vcab::shift::P id)
{
    for (auto& r : rows)
        if (r->id == id)
            return r.get();
    return nullptr;
}

void ShiftPage::paint (juce::Graphics& g)
{
    StagePage::paint (g);
    g.setColour (kPanel);
    g.fillRoundedRectangle (stripArea.toFloat(), 4.0f);
}

void ShiftPage::resized()
{
    auto r = getLocalBounds().reduced (kMargin, 0);
    // 一番上の行: 段の名前とオン/オフの右に、遅延モード
    auto header = layoutHeader (r);
    latencyCombo.setBounds (header.removeFromLeft (kLatencyComboWidth));

    const juce::Font font { juce::FontOptions (kFont) };
    auto textWidth = [&font] (const juce::String& t) { return juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, t)); };
    // 名前の欄の幅: 文字の幅＋Label の左の余白＋名前と部品の隙間
    auto labelWidth = [&] (std::initializer_list<P> ids)
    {
        int w = 0;
        for (auto id : ids)
            w = std::max (w, textWidth (row (id)->label.getText()));
        return w + kLabelInset + kLabelGap;
    };

    // 操作の帯（3 行 3 列）: 声に合わせる・探索下限・探索上限 ｜ ピッチ・有声フォルマント・無声フォルマント ｜ グラフの切り替え（可変・追従・EQ）
    // 右の列はボタンの幅。残りを左の 2 列で分ける（バーの長さは同じ）
    stripArea = r.removeFromTop (kStripRow * 3 + 14);
    {
        auto s = stripArea.reduced (10, 7);
        const int label1 = labelWidth ({ P::pitchMin, P::pitchMax });
        const int label2 = labelWidth ({ P::pitch, P::formant, P::unvoicedFormant });
        const int gap = 18;
        auto col3 = s.removeFromRight (kButtonWidth);
        s.removeFromRight (gap);
        const int bar = (s.getWidth() - gap - label1 - label2) / 2;
        auto col1 = s.removeFromLeft (label1 + bar);
        s.removeFromLeft (gap);
        auto col2 = s.removeFromLeft (label2 + bar);

        auto place = [this] (P id, juce::Rectangle<int> line, int labelW, int controlW)
        {
            auto* rw = row (id);
            line = line.reduced (0, 3);
            rw->label.setBounds (line.removeFromLeft (labelW));
            rw->slider.setBounds (line.removeFromLeft (controlW));
        };
        fitButton.setBounds (col1.removeFromTop (kStripRow).reduced (0, 3));
        place (P::pitchMin, col1.removeFromTop (kStripRow), label1, bar);
        place (P::pitchMax, col1.removeFromTop (kStripRow), label1, bar);
        place (P::pitch, col2.removeFromTop (kStripRow), label2, bar);
        place (P::formant, col2.removeFromTop (kStripRow), label2, bar);
        place (P::unvoicedFormant, col2.removeFromTop (kStripRow), label2, bar);
        for (auto& b : viewButtons)
            b.setBounds (col3.removeFromTop (kStripRow).reduced (0, 3));
    }

    // スペクトル（残り全部）
    r.removeFromTop (6);
    spectrum.setBounds (r.removeFromTop (r.getHeight() - kMargin));
}

void ShiftPage::tick()
{
    updateMeasure();
}
