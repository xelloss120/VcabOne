#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <cstring>

namespace
{
juce::String u8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

using vcab::one::Stage;

// ホストに見える名前に段の名前を付ける（5.1。例:「デノイズ: 抑制量上限」）
juce::String stageLabel (Stage s, const char* name) { return u8 (vcab::one::stageName (s)) + ": " + u8 (name); }

// ---- 単体 4 つのパラメータの作り（単体の createLayout と同じ。キーに段の頭、名前に段の名前を付ける） ----

void addDenoise (juce::AudioProcessorValueTreeState::ParameterLayout& layout)
{
    for (const auto& s : vcab::denoise::paramSpecs())
    {
        if (vcab::one::isMerged (Stage::denoise, static_cast<int> (s.id)))
            continue;
        const juce::ParameterID id { "dn_" + juce::String (s.key), 1 };
        const auto name = stageLabel (Stage::denoise, s.name);
        const auto unit = u8 (s.unit);
        switch (s.type)
        {
            case vcab::denoise::ParamType::floating:
            {
                // ホストには刻みのない「連続した値」として伝える（刻みは画面のつまみの側でだけ付ける。VcabDenoise と同じ）
                juce::NormalisableRange<float> range (s.minValue, s.maxValue);
                if (s.skewCentre > 0)
                    range.setSkewForCentre (s.skewCentre);
                const bool wholeSteps = s.step >= 1.0f;
                const bool fine = s.step > 0 && s.step < 0.1f;
                auto attributes = juce::AudioParameterFloatAttributes()
                                      .withLabel (unit)
                                      .withValueFromStringFunction ([] (const juce::String& text) { return text.getFloatValue(); })
                                      .withStringFromValueFunction ([unit, wholeSteps, fine] (float v, int)
                                      {
                                          const auto number = wholeSteps || std::abs (v) >= 100.0f ? juce::String (juce::roundToInt (v))
                                                                                                    : juce::String (v, fine ? 2 : 1);
                                          return number + " " + unit;
                                      });
                layout.add (std::make_unique<juce::AudioParameterFloat> (id, name, range, s.defaultValue, attributes));
                break;
            }
            case vcab::denoise::ParamType::toggle:
                layout.add (std::make_unique<juce::AudioParameterBool> (id, name, s.defaultValue >= 0.5f,
                                                                        juce::AudioParameterBoolAttributes().withAutomatable (! vcab::denoise::isUiSetting (s.id))));
                break;
            case vcab::denoise::ParamType::choice:
            {
                juce::StringArray items;
                for (auto* c : s.choices)
                    items.add (u8 (c));
                jassert (items.size() >= 2);
                layout.add (std::make_unique<juce::AudioParameterChoice> (id, name, items, static_cast<int> (s.defaultValue),
                                                                          juce::AudioParameterChoiceAttributes().withAutomatable (! vcab::denoise::isUiSetting (s.id))));
                break;
            }
        }
    }
}

void addShift (juce::AudioProcessorValueTreeState::ParameterLayout& layout)
{
    for (const auto& p : vcab::shift::paramTable())
    {
        if (vcab::one::isMerged (Stage::shift, static_cast<int> (p.id)))
            continue;
        const juce::ParameterID id { "sh_" + juce::String (p.key), 1 };
        const auto name = stageLabel (Stage::shift, p.name);
        switch (p.type)
        {
            case vcab::shift::ParamType::real:
            {
                juce::NormalisableRange<float> range (p.minValue, p.maxValue, p.step);
                if (p.skewCentre > 0.0f)
                    range.setSkewForCentre (p.skewCentre);
                const auto unit = u8 (p.unit);
                const int decimals = p.step >= 1.0f ? 0 : 1;
                // ピッチとフォルマントは、半音に倍率（%）を併記する（VcabShift と同じ）
                const bool ratio = p.id == vcab::shift::P::pitch || p.id == vcab::shift::P::formant || p.id == vcab::shift::P::unvoicedFormant;
                layout.add (std::make_unique<juce::AudioParameterFloat> (
                    id, name, range, p.defaultValue,
                    juce::AudioParameterFloatAttributes().withLabel (unit).withStringFromValueFunction (
                        [decimals, unit, ratio] (float v, int)
                        {
                            auto s = juce::String (v, decimals) + " " + unit;
                            if (ratio)
                                s << u8 ("（") << juce::roundToInt (100.0 * std::exp2 (v / 12.0)) << u8 ("%）");
                            return s;
                        })));
                break;
            }
            case vcab::shift::ParamType::choice:
            {
                juce::StringArray choices;
                for (const auto* c : p.choices)
                    choices.add (u8 (c));
                layout.add (std::make_unique<juce::AudioParameterChoice> (id, name, choices, static_cast<int> (p.defaultValue)));
                break;
            }
        }
    }
}

// トーンとレベルは同じ作り（レベルだけ、比（:1）の書き方と、オートメーションの対象の指定が実数にも付く）
template <typename Table, typename IsUi>
void addToneOrLevel (juce::AudioProcessorValueTreeState::ParameterLayout& layout, Stage stage, const Table& table, IsUi isUiSetting, bool levelStyle)
{
    using Info = typename Table::value_type;
    for (const Info& p : table)
    {
        if (vcab::one::isMerged (stage, static_cast<int> (p.id)))
            continue;
        const juce::ParameterID id { juce::String (vcab::one::stagePrefix (stage)) + p.key, 1 };
        const auto name = stageLabel (stage, p.name);
        const bool automatable = ! isUiSetting (p.id);
        switch (static_cast<int> (p.type))
        {
            case 0: // real
            {
                juce::NormalisableRange<float> range (p.minValue, p.maxValue, p.step);
                if (p.skewCentre > 0.0f)
                    range.setSkewForCentre (p.skewCentre);
                const auto unit = u8 (p.unit);
                const int decimals = p.step >= 1.0f ? 0 : (p.step < 0.1f ? 2 : 1);
                const bool hz = juce::String (p.unit) == "Hz";
                const bool ratio = levelStyle && juce::String (p.unit) == ":1";
                // トーンは増減と感度に + を付ける。レベルはゲイン（範囲が 0 をまたぐもの）だけ
                const bool signedValue = levelStyle ? (p.minValue < 0.0f && p.maxValue > 0.0f) : p.minValue < 0.0f;
                auto attributes = juce::AudioParameterFloatAttributes().withLabel (unit).withStringFromValueFunction (
                                      [decimals, unit, hz, ratio, signedValue] (float v, int)
                                      {
                                          if (ratio)
                                              return juce::String (v, decimals) + ":1";
                                          // 1kHz 以上は kHz で出す（打ち込みは Hz の数で読む）
                                          if (hz && v >= 1000.0f)
                                              return juce::String (v / 1000.0f, 2) + " kHz";
                                          const auto number = juce::String (v, decimals);
                                          return ((v > 0.0f && signedValue) ? "+" : "") + number + " " + unit;
                                      })
                                      .withValueFromStringFunction ([hz] (const juce::String& text)
                                      {
                                          const float v = text.getFloatValue();
                                          return hz && text.containsIgnoreCase ("k") ? v * 1000.0f : v;
                                      });
                if (levelStyle)
                    attributes = attributes.withAutomatable (automatable);
                layout.add (std::make_unique<juce::AudioParameterFloat> (id, name, range, p.defaultValue, attributes));
                break;
            }
            case 1: // toggle
                layout.add (std::make_unique<juce::AudioParameterBool> (id, name, p.defaultValue >= 0.5f,
                                                                        juce::AudioParameterBoolAttributes().withAutomatable (automatable)));
                break;
            default: // choice
            {
                juce::StringArray choices;
                for (const auto* c : p.choices)
                    choices.add (u8 (c));
                layout.add (std::make_unique<juce::AudioParameterChoice> (id, name, choices, static_cast<int> (p.defaultValue),
                                                                          juce::AudioParameterChoiceAttributes().withAutomatable (automatable)));
                break;
            }
        }
    }
}

constexpr Stage kStages[] { Stage::denoise, Stage::shift, Stage::tone, Stage::level };

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout VcabOneProcessor::createLayout()
{
    static_assert (static_cast<int> (vcab::tone::ParamType::real) == 0 && static_cast<int> (vcab::tone::ParamType::toggle) == 1);
    static_assert (static_cast<int> (vcab::level::ParamType::real) == 0 && static_cast<int> (vcab::level::ParamType::toggle) == 1);

    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    // 全体（5.1）: バイパス、入力チャンネル
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { vcab::one::keys::bypass, 1 }, u8 ("バイパス"), false));
    {
        const auto& s = vcab::denoise::spec (vcab::denoise::P::inputChannel);
        juce::StringArray items;
        for (auto* c : s.choices)
            items.add (u8 (c));
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { vcab::one::keys::inputChannel, 1 }, u8 (s.name), items,
                                                                  static_cast<int> (s.defaultValue), juce::AudioParameterChoiceAttributes().withAutomatable (false)));
    }
    // 段ごと: オン/オフ（各段のバイパスを裏返したもの）と、単体の表の項目
    for (const auto s : kStages)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { vcab::one::keys::stageOn (s), 1 }, stageLabel (s, "オン"), true));
        switch (s)
        {
            case Stage::denoise: addDenoise (layout); break;
            case Stage::shift:   addShift (layout); break;
            case Stage::tone:    addToneOrLevel (layout, s, vcab::tone::paramTable(), vcab::tone::isUiSetting, false); break;
            case Stage::level:
                addToneOrLevel (layout, s, vcab::level::paramTable(), vcab::level::isUiSetting, true);
                break;
        }
    }
    return layout;
}

VcabOneProcessor::VcabOneProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VcabOne", createLayout())
{
    auto find = [this] (Stage s, const char* key, juce::RangedAudioParameter*& param, std::atomic<float>*& raw)
    {
        const auto id = juce::String (vcab::one::stagePrefix (s)) + key;
        param = apvts.getParameter (id);
        raw = apvts.getRawParameterValue (id);
    };
    for (const auto& p : vcab::denoise::paramSpecs())
        if (! vcab::one::isMerged (Stage::denoise, static_cast<int> (p.id)))
            find (Stage::denoise, p.key, dnParams[static_cast<size_t> (p.id)], dnRaw[static_cast<size_t> (p.id)]);
    for (const auto& p : vcab::shift::paramTable())
        if (! vcab::one::isMerged (Stage::shift, static_cast<int> (p.id)))
            find (Stage::shift, p.key, shParams[static_cast<size_t> (p.id)], shRaw[static_cast<size_t> (p.id)]);
    for (const auto& p : vcab::tone::paramTable())
        if (! vcab::one::isMerged (Stage::tone, static_cast<int> (p.id)))
            find (Stage::tone, p.key, tnParams[static_cast<size_t> (p.id)], tnRaw[static_cast<size_t> (p.id)]);
    for (const auto& p : vcab::level::paramTable())
        if (! vcab::one::isMerged (Stage::level, static_cast<int> (p.id)))
            find (Stage::level, p.key, lvParams[static_cast<size_t> (p.id)], lvRaw[static_cast<size_t> (p.id)]);
    for (const auto s : kStages)
    {
        onParams[static_cast<size_t> (s)] = apvts.getParameter (vcab::one::keys::stageOn (s));
        onRaw[static_cast<size_t> (s)] = apvts.getRawParameterValue (vcab::one::keys::stageOn (s));
    }
    bypassParam = apvts.getParameter (vcab::one::keys::bypass);
    bypassRaw = apvts.getRawParameterValue (vcab::one::keys::bypass);
    inputParam = apvts.getParameter (vcab::one::keys::inputChannel);
    inputRaw = apvts.getRawParameterValue (vcab::one::keys::inputChannel);

    apvts.addParameterListener ("dn_noise_only", this);
    startTimerHz (20);
}

VcabOneProcessor::~VcabOneProcessor()
{
    stopTimer();
    apvts.removeParameterListener ("dn_noise_only", this);
}

void VcabOneProcessor::parameterChanged (const juce::String& id, float value)
{
    // 試聴は同時に 1 つだけ（5.3）: 抑制ノイズ試聴をオンにしたら、削った音だけを聞くを切る
    if (id == "dn_noise_only" && value >= 0.5f)
        toneListen.store (false);
}

void VcabOneProcessor::timerCallback()
{
    // ボイチェンの探索下限を変えると遅延が変わる。ホストへの報告は、音の処理のスレッドからではなく、ここで行う（VcabShift と同じ）
    const int latency = reportedLatency.load();
    if (latency != getLatencySamples())
        setLatencySamples (latency);
}

bool VcabOneProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto ok = [] (const juce::AudioChannelSet& s) { return s == juce::AudioChannelSet::mono() || s == juce::AudioChannelSet::stereo(); };
    return ok (layouts.getMainInputChannelSet()) && ok (layouts.getMainOutputChannelSet());
}

double VcabOneProcessor::getTailLengthSeconds() const
{
    double levelTail = 0.01;
    if (lvRaw[static_cast<size_t> (vcab::level::P::reverbOn)]->load() >= 0.5f)
        levelTail += 0.001 * lvRaw[static_cast<size_t> (vcab::level::P::reverbPredelay)]->load() + lvRaw[static_cast<size_t> (vcab::level::P::reverbTime)]->load();
    return 0.1 + 0.1 + levelTail;
}

vcab::one::Values VcabOneProcessor::currentValues() const
{
    vcab::one::Values v;
    for (size_t i = 0; i < dnRaw.size(); ++i)
        if (dnRaw[i] != nullptr)
            v.dn.v[i] = dnRaw[i]->load();
    for (size_t i = 0; i < shRaw.size(); ++i)
        if (shRaw[i] != nullptr)
            v.sh[i] = shRaw[i]->load();
    for (size_t i = 0; i < tnRaw.size(); ++i)
        if (tnRaw[i] != nullptr)
            v.tn[i] = tnRaw[i]->load();
    for (size_t i = 0; i < lvRaw.size(); ++i)
        if (lvRaw[i] != nullptr)
            v.lv[i] = lvRaw[i]->load();
    for (size_t i = 0; i < onRaw.size(); ++i)
        v.on[i] = onRaw[i]->load() >= 0.5f;
    v.bypass = bypassRaw->load() >= 0.5f;
    v.inputChannel = static_cast<int> (inputRaw->load() + 0.5f);
    v.syncBypass();
    return v;
}

juce::RangedAudioParameter* VcabOneProcessor::stageParam (Stage s, int index) const
{
    switch (s)
    {
        case Stage::denoise: return dnParams[static_cast<size_t> (index)];
        case Stage::shift:   return shParams[static_cast<size_t> (index)];
        case Stage::tone:    return tnParams[static_cast<size_t> (index)];
        case Stage::level:   return lvParams[static_cast<size_t> (index)];
    }
    return nullptr;
}

void VcabOneProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    maxBlock = std::max (samplesPerBlock, 16);
    currentRate.store (sampleRate);
    denoise.currentSampleRate.store (sampleRate);
    selector.prepare (sampleRate);
    processing.prepare (sampleRate, maxBlock, currentValues());
    for (auto* v : { &mono, &before, &afterDenoise, &afterShift, &afterTone, &mixCurve })
        v->assign (static_cast<size_t> (maxBlock), 0.0f);
    // 遅延は一番長くて約 61ms（探索下限 40Hz）。余裕を見て 0.25 秒と塊の分
    const int ring = vcab::one::nextPow2 (static_cast<int> (sampleRate * 0.25) + maxBlock);
    dryRing.assign (static_cast<size_t> (ring), 0.0f);
    dryMask = ring - 1;
    dryPos = 0;
    mixStep = static_cast<float> (1.0 / (0.010 * sampleRate));
    firstBlock = true;
    reportedLatency.store (processing.latency());
    setLatencySamples (processing.latency());
    recorder.prepare (sampleRate, maxBlock);
}

void VcabOneProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    if (total == 0 || mono.empty())
        return;

    const auto values = currentValues();
    processing.denoiseEngine().setRealtime (! isNonRealtime()); // ホストが書き出し中なら、声の判定をその場で計算する
    processing.setToneListen (toneListen.load());
    const int numIn = std::min (getTotalNumInputChannels(), 2);
    const int numOut = getTotalNumOutputChannels();
    const float bypassTarget = values.bypass ? 1.0f : 0.0f;
    if (firstBlock)
    {
        bypassMix = bypassTarget;
        firstBlock = false;
    }
    const vcab::one::Chain::Taps taps { afterDenoise.data(), afterShift.data(), afterTone.data() };

    // prepareToPlay で申告されたより大きな塊が来たときは、区切って処理する（音の処理のスレッドで確保しないように）
    for (int start = 0; start < total; start += maxBlock)
    {
        const int n = std::min (maxBlock, total - start);
        const float* in[2] = { numIn > 0 ? buffer.getReadPointer (0, start) : nullptr, numIn > 1 ? buffer.getReadPointer (1, start) : nullptr };
        selector.process (in, numIn, n, values.inputChannel, mono.data());
        if (numIn > 0)
            usedInputChannel.store (selector.autoChannelInUse());
        // 全体のバイパス用に、入力チャンネルで選んだ音を溜める（単体と同じく、バイパス中もこの音を全部の出力に出す）
        for (int i = 0; i < n; ++i)
            dryRing[static_cast<size_t> ((dryPos + i) & dryMask)] = mono[static_cast<size_t> (i)];

        recorder.writeInput (in, numIn, n); // 録音（素の音。出力で上書きされる前に）

        std::copy (mono.begin(), mono.begin() + n, before.begin());
        processing.process (mono.data(), n, values, &taps);
        const int latency = processing.latency();
        reportedLatency.store (latency);

        denoise.inputAnalysis.push (before.data(), n);
        denoise.outputAnalysis.push (afterDenoise.data(), n);
        shift.inputFifo.push (afterDenoise.data(), n);
        shift.outputFifo.push (afterShift.data(), n);
        tone.inputFifo.push (afterShift.data(), n);
        tone.outputFifo.push (afterTone.data(), n);

        // 出力: 全部のチャンネルに同じ音。全体のバイパスは、入力チャンネルで選んだ音を遅延の分遅らせたものに 10ms でつなぐ
        bool anyBypass = bypassMix != 0.0f || bypassTarget != 0.0f;
        for (int i = 0; i < n; ++i)
        {
            bypassMix += std::clamp (bypassTarget - bypassMix, -mixStep, mixStep);
            mixCurve[static_cast<size_t> (i)] = bypassMix;
        }
        for (int c = 0; c < numOut; ++c)
        {
            float* dst = buffer.getWritePointer (c, start);
            if (! anyBypass)
            {
                std::copy (mono.begin(), mono.begin() + n, dst);
                continue;
            }
            for (int i = 0; i < n; ++i)
            {
                const float m = mixCurve[static_cast<size_t> (i)];
                const float d = dryRing[static_cast<size_t> ((dryPos + i - latency) & dryMask)];
                dst[i] = mono[static_cast<size_t> (i)] + (d - mono[static_cast<size_t> (i)]) * m;
            }
        }
        recorder.writeOutput (numOut > 0 ? buffer.getReadPointer (0, start) : mono.data(), n); // 録音（出力。全部のチャンネルに同じ音）
        if (auto* m = monitor.load (std::memory_order_acquire)) // モニター（EXE だけ）
            m->push (numOut > 0 ? buffer.getReadPointer (0, start) : mono.data(), n, currentRate.load (std::memory_order_relaxed));
        dryPos += n;
    }
}

void VcabOneProcessor::resetParams (const std::function<bool (const juce::String&)>& which)
{
    for (auto* param : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            if (which (ranged->getParameterID()))
            {
                // ホストに 1 回の操作として伝える（オートメーションの書き込みや元に戻すで、値が飛ばないように）
                ranged->beginChangeGesture();
                ranged->setValueNotifyingHost (ranged->getDefaultValue());
                ranged->endChangeGesture();
            }
}

void VcabOneProcessor::resetAllParameters()
{
    // 入力チャンネルは環境（オーディオインターフェース）に合わせた設定なので、戻さない。学習したノイズも消さない
    resetParams ([] (const juce::String& id) { return id != vcab::one::keys::inputChannel; });
    toneListen.store (false);
}

void VcabOneProcessor::resetStage (Stage s)
{
    const juce::String prefix = vcab::one::stagePrefix (s);
    resetParams ([&prefix] (const juce::String& id) { return id.startsWith (prefix); });
    if (s == Stage::tone)
        toneListen.store (false);
}

juce::AudioProcessorEditor* VcabOneProcessor::createEditor()
{
    return new VcabOneEditor (*this);
}

void VcabOneProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
    {
        // デノイズの学習した値（常に保存する。消したいときは「学習ノイズ削除」。VcabDenoise と同じ）
        xml->removeAttribute ("learnedNoise");
        const auto learned = processing.denoiseEngine().exportLearned();
        if (! learned.empty())
        {
            juce::MemoryBlock block (learned.data(), learned.size() * sizeof (float));
            xml->setAttribute ("learnedNoise", block.toBase64Encoding());
        }
        copyXmlToBinary (*xml, destData);
    }
}

void VcabOneProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            // 学習した値。入っていない設定を読み込んだときは、空を渡して消す（前に覚えた値が残らないように）
            std::vector<float> learned;
            juce::MemoryBlock block;
            if (xml->hasAttribute ("learnedNoise") && block.fromBase64Encoding (xml->getStringAttribute ("learnedNoise")))
            {
                learned.resize (block.getSize() / sizeof (float));
                std::memcpy (learned.data(), block.getData(), learned.size() * sizeof (float));
            }
            processing.denoiseEngine().importLearned (std::move (learned));
            xml->removeAttribute ("learnedNoise"); // 設定値の木には入れない
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
        }
}

// ---- 段ごとの窓口 ----

juce::AudioProcessorValueTreeState& DenoiseFace::state() { return owner.state(); }
vcab::denoise::EngineMeters& DenoiseFace::meters() { return owner.chain().denoiseEngine().meters; }
void DenoiseFace::requestLearning (bool start) { owner.chain().denoiseEngine().requestLearning (start); }
void DenoiseFace::requestClearLearned() { owner.chain().denoiseEngine().requestClearLearned(); }
void DenoiseFace::resetParameters() { owner.resetStage (Stage::denoise); }
vcab::denoise::ParamValues DenoiseFace::currentParams() const
{
    auto p = owner.currentValues().dn;
    p.set (vcab::denoise::P::inputChannel, owner.inputChannelParam()->convertFrom0to1 (owner.inputChannelParam()->getValue()));
    return p;
}

juce::AudioProcessorValueTreeState& ShiftFace::state() { return owner.state(); }
juce::RangedAudioParameter* ShiftFace::param (vcab::shift::P id) const
{
    if (id == vcab::shift::P::inputChannel)
        return owner.inputChannelParam();
    return owner.stageParam (Stage::shift, static_cast<int> (id));
}
float ShiftFace::value (vcab::shift::P id) const
{
    auto* p = param (id);
    return p->convertFrom0to1 (p->getValue());
}
vcab::shift::Settings ShiftFace::currentSettings() const
{
    std::array<float, vcab::shift::kNumParams> v {};
    for (int i = 0; i < vcab::shift::kNumParams; ++i)
        v[static_cast<size_t> (i)] = value (static_cast<vcab::shift::P> (i));
    return vcab::shift::Settings::fromValues (v);
}
const vcab::shift::EngineStatus& ShiftFace::status() const { return owner.chain().shiftEngine().status(); }
double ShiftFace::sampleRate() const { return owner.sampleRate(); }
int ShiftFace::latency() const { return owner.latency(); }
void ShiftFace::resetParameters() { owner.resetStage (Stage::shift); }

juce::AudioProcessorValueTreeState& ToneFace::state() { return owner.state(); }
juce::RangedAudioParameter* ToneFace::param (vcab::tone::P id) const
{
    if (id == vcab::tone::P::bypass)
        return owner.onParam (Stage::tone);
    if (id == vcab::tone::P::inputChannel)
        return owner.inputChannelParam();
    return owner.stageParam (Stage::tone, static_cast<int> (id));
}
float ToneFace::value (vcab::tone::P id) const
{
    auto* p = param (id);
    const float v = p->convertFrom0to1 (p->getValue());
    return id == vcab::tone::P::bypass ? 1.0f - v : v; // バイパスは段のオンの裏返し
}
vcab::tone::Settings ToneFace::currentSettings() const
{
    std::array<float, vcab::tone::kNumParams> v {};
    for (int i = 0; i < vcab::tone::kNumParams; ++i)
        v[static_cast<size_t> (i)] = value (static_cast<vcab::tone::P> (i));
    return vcab::tone::Settings::fromValues (v);
}
vcab::tone::EngineMeters& ToneFace::meters() { return owner.chain().toneEngine().meters; }
double ToneFace::sampleRate() const { return owner.sampleRate(); }
void ToneFace::resetParameters() { owner.resetStage (Stage::tone); }
bool ToneFace::listenRemoved() const { return owner.toneListen.load(); }
void ToneFace::setListenRemoved (bool on)
{
    owner.toneListen.store (on);
    // 試聴は同時に 1 つだけ（5.3）: 削った音だけを聞くをオンにしたら、抑制ノイズ試聴を切る
    if (auto* p = owner.stageParam (Stage::denoise, static_cast<int> (vcab::denoise::P::noiseOnly)); on && p->getValue() >= 0.5f)
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (0.0f);
        p->endChangeGesture();
    }
}

juce::AudioProcessorValueTreeState& LevelFace::state() { return owner.state(); }
juce::RangedAudioParameter* LevelFace::param (vcab::level::P id) const
{
    if (id == vcab::level::P::bypass)
        return owner.onParam (Stage::level);
    if (id == vcab::level::P::inputChannel)
        return owner.inputChannelParam();
    return owner.stageParam (Stage::level, static_cast<int> (id));
}
float LevelFace::value (vcab::level::P id) const
{
    auto* p = param (id);
    const float v = p->convertFrom0to1 (p->getValue());
    return id == vcab::level::P::bypass ? 1.0f - v : v;
}
vcab::level::Settings LevelFace::currentSettings() const
{
    std::array<float, vcab::level::kNumParams> v {};
    for (int i = 0; i < vcab::level::kNumParams; ++i)
        v[static_cast<size_t> (i)] = value (static_cast<vcab::level::P> (i));
    return vcab::level::Settings::fromValues (v);
}
vcab::level::MeterRing& LevelFace::meters() { return owner.chain().levelEngine().meters; }
void LevelFace::resetParameters() { owner.resetStage (Stage::level); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VcabOneProcessor();
}
