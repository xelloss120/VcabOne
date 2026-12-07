#include "MonitorOutput.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr const char* kSettingKey = "monitorDevice";
constexpr int kCheckMs = 1000;       // 選んだ先と今の状態を見直す間隔
constexpr int kRetryTicks = 5;       // 開けなかったデバイスを開き直すまで（見直しの回数）

juce::String utf8 (const char* text) { return juce::String::fromUTF8 (text); }
} // namespace

MonitorOutput::MonitorOutput (juce::PropertySet* s) : settings (s)
{
    type.reset (juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (juce::WASAPIDeviceMode::shared));
    if (type != nullptr)
    {
        type->addListener (this);
        type->scanForDevices();
        names = type->getDeviceNames (false);
    }
    if (settings != nullptr)
        selected = settings->getValue (kSettingKey);
    reconcile();
    startTimer (kCheckMs);
}

MonitorOutput::~MonitorOutput()
{
    stopTimer();
    close();
    if (type != nullptr)
        type->removeListener (this);
}

// ---- モニターのデバイスのスレッド ----

void MonitorOutput::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    const int block = std::max (d->getCurrentBufferSizeSamples(), 1);
    mono.assign (static_cast<size_t> (block), 0.0f);
    resampler.prepare (d->getCurrentSampleRate(), block);
}

void MonitorOutput::audioDeviceStopped()
{
    resampler.stop();
}

void MonitorOutput::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputChannelData, int numOutputChannels,
                                                      int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    if (numSamples > static_cast<int> (mono.size()))
        std::fill (mono.begin(), mono.end(), 0.0f);
    else
        resampler.pull (mono.data(), numSamples);
    for (int c = 0; c < numOutputChannels; ++c)
        if (outputChannelData[c] != nullptr)
        {
            if (numSamples > static_cast<int> (mono.size()))
                std::fill (outputChannelData[c], outputChannelData[c] + numSamples, 0.0f);
            else
                std::copy (mono.begin(), mono.begin() + numSamples, outputChannelData[c]);
        }
}

// ---- 画面のスレッド ----

void MonitorOutput::select (const juce::String& name)
{
    selected = name;
    if (settings != nullptr)
        settings->setValue (kSettingKey, selected);
    failedName = {};
    reconcile();
}

void MonitorOutput::audioDeviceListChanged()
{
    if (type == nullptr)
        return;
    names = type->getDeviceNames (false);
    ++version;
    failedName = {};
    reconcile();
}

juce::String MonitorOutput::desiredName (juce::String& why) const
{
    if (selected.isEmpty())
        return {};
    juce::String name;
    if (selected == kDefault)
    {
        if (names.isEmpty())
        {
            why = utf8 ("出力デバイスが見つかりません。");
            return {};
        }
        name = names[0];
    }
    else if (names.contains (selected))
        name = selected;
    else
    {
        why = utf8 ("選んだデバイスが見つかりません（外したかもしれません）: ") + selected;
        return {};
    }
    if (name == mainOutputName())
    {
        why = utf8 ("メインの出力と同じデバイスなので、流していません: ") + name;
        return {};
    }
    return name;
}

void MonitorOutput::reconcile()
{
    juce::String why;
    const auto want = desiredName (why);
    if (want != openName)
    {
        close();
        if (want.isNotEmpty() && (want != failedName || --retryTicks <= 0))
            open (want);
    }
    if (device != nullptr)
        statusText = utf8 ("出力の音を流しています: ") + openName;
    else if (want.isNotEmpty() && want == failedName)
        statusText = utf8 ("デバイスを開けませんでした: ") + want;
    else
        statusText = why;
}

void MonitorOutput::open (const juce::String& name)
{
    if (type == nullptr)
        return;
    std::unique_ptr<juce::AudioIODevice> d (type->createDevice (name, {}));
    if (d == nullptr)
    {
        failedName = name;
        retryTicks = kRetryTicks;
        return;
    }
    // サンプルレートは、メインと同じものが選べればそれ（速さの補正だけで済む）、なければ 48kHz、それもなければ一番高いもの
    const auto rates = d->getAvailableSampleRates();
    double rate = 0.0;
    const double fsIn = resampler.inputRate();
    if (fsIn > 0.0 && rates.contains (fsIn))
        rate = fsIn;
    else if (rates.contains (48000.0))
        rate = 48000.0;
    else if (! rates.isEmpty())
        rate = rates.getLast();
    juce::BigInteger outs;
    outs.setRange (0, std::min (2, d->getOutputChannelNames().size()), true); // 左右だけ（多チャンネルのデバイスでも後ろのスピーカーには出さない）
    const auto error = d->open ({}, outs, rate, d->getDefaultBufferSize());
    if (error.isNotEmpty())
    {
        failedName = name;
        retryTicks = kRetryTicks;
        return;
    }
    device = std::move (d);
    openName = name;
    failedName = {};
    device->start (this);
}

void MonitorOutput::close()
{
    if (device != nullptr)
    {
        device->stop();
        device->close();
        device.reset();
    }
    resampler.stop();
    openName = {};
}
