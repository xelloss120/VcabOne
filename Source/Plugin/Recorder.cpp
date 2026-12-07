#include "Recorder.h"

#include <algorithm>
#include <cmath>

namespace
{
std::unique_ptr<juce::PropertiesFile> openSettings()
{
    // EXE の設定（VcabOne.settings）と同じフォルダに、別のファイルで持つ（VST3 と EXE で共通）
    juce::PropertiesFile::Options o;
    o.applicationName = "VcabOneRecord";
    o.folderName = "VcabOne";
    o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    return std::make_unique<juce::PropertiesFile> (o);
}

// 入力が 2 チャンネルで、片方がほぼ使われていない（もう片方より 40dB 以上小さい）ときは、使っている側の音を写す
// （聞いたときに片側だけから聞こえないように。2 チャンネルとも使っているときは、そのまま）
void fillUnusedChannel (juce::AudioBuffer<float>& input, int start, int length)
{
    if (input.getNumChannels() != 2 || length <= 0)
        return;
    const float rms0 = input.getRMSLevel (0, start, length), rms1 = input.getRMSLevel (1, start, length);
    constexpr float kUnused = 0.01f; // -40dB
    if (rms1 < rms0 * kUnused)
        input.copyFrom (1, start, input, 0, start, length);
    else if (rms0 < rms1 * kUnused)
        input.copyFrom (0, start, input, 1, start, length);
}

// 輪の pos から n 標本を書く（src が nullptr なら 0）。割り算は 1 回で、端で 2 つに分けて写す
void toRing (std::vector<float>& ring, int64_t capacity, int64_t pos, const float* src, int n) noexcept
{
    const auto start = static_cast<int> (pos % capacity);
    const int first = std::min (n, static_cast<int> (capacity) - start);
    float* dst = ring.data();
    if (src == nullptr)
    {
        std::fill (dst + start, dst + start + first, 0.0f);
        std::fill (dst, dst + (n - first), 0.0f);
        return;
    }
    std::copy (src, src + first, dst + start);
    std::copy (src + first, src + n, dst);
}

// 輪の pos から n 標本を読む
void fromRing (const std::vector<float>& ring, int64_t capacity, int64_t pos, float* dst, int n) noexcept
{
    const auto start = static_cast<int> (pos % capacity);
    const int first = std::min (n, static_cast<int> (capacity) - start);
    std::copy (ring.data() + start, ring.data() + start + first, dst);
    std::copy (ring.data(), ring.data() + (n - first), dst + first);
}

bool writeWav (const juce::File& file, double fs, const juce::AudioBuffer<float>& buffer, int start, int length, juce::String& error)
{
    juce::TemporaryFile tmp (file);
    {
        std::unique_ptr<juce::OutputStream> stream = tmp.getFile().createOutputStream();
        if (stream == nullptr)
        {
            error = juce::String::fromUTF8 ("ファイルを作れませんでした: ") + file.getFullPathName();
            return false;
        }
        juce::WavAudioFormat wav;
        const auto options = juce::AudioFormatWriterOptions {}.withSampleRate (fs).withNumChannels (buffer.getNumChannels()).withBitsPerSample (32)
                                 .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream, options));
        if (w == nullptr || ! w->writeFromAudioSampleBuffer (buffer, start, length))
        {
            error = juce::String::fromUTF8 ("書き込めませんでした: ") + file.getFullPathName();
            return false;
        }
    }
    if (! tmp.overwriteTargetFileWithTemporary())
    {
        error = juce::String::fromUTF8 ("ファイルを置けませんでした（開いているか、書き込めない場所かもしれません）: ") + file.getFullPathName();
        return false;
    }
    return true;
}
} // namespace

Recorder::Recorder()
    : writer (juce::ThreadPoolOptions {}.withThreadName ("VcabOne Record").withNumberOfThreads (1))
{
}

Recorder::~Recorder()
{
    writer.removeAllJobs (false, 10000); // 書いている途中なら、書き終わるまで待つ
}

void Recorder::prepare (double sampleRate, int maxBlockSize)
{
    const juce::SpinLock::ScopedLockType lock (bufferLock);
    rate = sampleRate;
    maxBlock = std::max (maxBlockSize, 1);
    keep = static_cast<int64_t> (std::ceil (kSeconds * sampleRate));
    capacity = keep + 4 * static_cast<int64_t> (maxBlock); // 写している間に書かれる分の余裕
    for (auto& r : ring)
        r.assign (static_cast<size_t> (capacity), 0.0f);
    written.store (0);
    inChannels.store (0);
}

void Recorder::writeInput (const float* const* in, int numIn, int n) noexcept
{
    if (capacity == 0)
        return;
    numIn = std::clamp (numIn, 0, 2);
    inChannels.store (numIn, std::memory_order_relaxed);
    const int64_t pos = written.load (std::memory_order_relaxed);
    for (int c = 0; c < numIn; ++c)
        toRing (ring[c], capacity, pos, in[c], n);
}

void Recorder::writeOutput (const float* out, int n) noexcept
{
    if (capacity == 0)
        return;
    const int64_t pos = written.load (std::memory_order_relaxed);
    toRing (ring[2], capacity, pos, out, n);
    written.store (pos + n, std::memory_order_release);
}

std::shared_ptr<Recorder::Take> Recorder::take()
{
    const juce::SpinLock::ScopedLockType lock (bufferLock);
    if (capacity == 0)
        return {};
    const int64_t t1 = written.load (std::memory_order_acquire);
    const int len = static_cast<int> (std::min (t1, keep));
    if (len <= 0)
        return {};

    auto t = std::make_shared<Take>();
    t->sampleRate = rate;
    const int numIn = inChannels.load (std::memory_order_relaxed);
    t->input.setSize (numIn, len);
    t->output.setSize (1, len);
    const int64_t first = t1 - len;
    for (int c = 0; c < numIn; ++c)
        fromRing (ring[c], capacity, first, t->input.getWritePointer (c), len);
    fromRing (ring[2], capacity, first, t->output.getWritePointer (0), len);

    // 写している間に音の処理が進んだ分（と、書きかけの塊の分）が、余裕を超えて古い側を上書きしていたら、そこを飛ばす
    const int64_t t2 = written.load (std::memory_order_acquire);
    const int64_t lost = (t2 - t1) + maxBlock - (capacity - len);
    t->start = static_cast<int> (std::clamp<int64_t> (lost, 0, len));
    return t->length() > 0 ? t : nullptr;
}

void Recorder::save (std::shared_ptr<Take> t, const juce::File& base, std::function<void (bool, juce::String)> done)
{
    writer.addJob ([t, base, done]
    {
        juce::String error;
        bool ok = true;
        fillUnusedChannel (t->input, t->start, t->length());
        if (t->input.getNumChannels() > 0)
            ok = writeWav (inFile (base), t->sampleRate, t->input, t->start, t->length(), error);
        if (ok)
            ok = writeWav (outFile (base), t->sampleRate, t->output, t->start, t->length(), error);
        juce::MessageManager::callAsync ([done, ok, error] { if (done) done (ok, error); });
    });
}

juce::File Recorder::lastFolder()
{
    const auto path = openSettings()->getValue ("folder");
    if (juce::File::isAbsolutePath (path) && juce::File (path).isDirectory())
        return juce::File (path);
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
}

void Recorder::setLastFolder (const juce::File& folder)
{
    auto settings = openSettings();
    settings->setValue ("folder", folder.getFullPathName());
    settings->saveIfNeeded();
}
