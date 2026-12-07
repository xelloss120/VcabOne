// モニター（MonitorOutput）の、2 つのデバイスの間をつなぐ部分。デバイスに依存しないので、試験ツール（Tools/MonitorTest）でも使う。
//   - 書く側（メインの音の処理のスレッド）: push。輪に書くだけ
//   - 読む側（モニターのデバイスのスレッド）: pull。輪の溜まり具合をならした値が狙いより多ければ少し速く、少なければ少し遅く
//     （最大 0.3%）読み、窓関数付き sinc（JUCE の WindowedSincInterpolator、200 点）で補間して、
//     モニターのデバイスのサンプルレートの音にする（Lagrange は高い音で元の音にない音が出た。CLAUDE.md 8.3）
//   - サンプルレートが違っても、時計が少しずつずれても、音を捨てたり繰り返したりせずにつなぐ
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

class DriftResampler
{
public:
    static constexpr int kRingSize = 1 << 18; // 48kHz で約 5.5 秒

    DriftResampler() : ring (static_cast<size_t> (kRingSize), 0.0f) {}

    // ---- 書く側 ----
    void push (const float* data, int n, double sampleRate) noexcept
    {
        rateIn.store (sampleRate, std::memory_order_relaxed);
        if (! active.load (std::memory_order_acquire) || data == nullptr || n <= 0)
            return;
        lastPush.store (n, std::memory_order_relaxed);
        const int64_t w = writePos.load (std::memory_order_relaxed);
        const int64_t r = readPos.load (std::memory_order_acquire);
        if (kRingSize - (w - r) < n)
            return; // 読む側が止まっているなど。あふれた分は捨てる（読む側が溜まり具合を見て合わせ直す）
        for (int i = 0; i < n; ++i)
            ring[static_cast<size_t> ((w + i) & (kRingSize - 1))] = data[i];
        writePos.store (w + n, std::memory_order_release);
    }

    double inputRate() const noexcept { return rateIn.load (std::memory_order_relaxed); }

    // ---- 読む側 ----
    // 読み始める前に（モニターのデバイスを始める前）
    void prepare (double outputRate, int maxBlock)
    {
        rateOut = outputRate;
        // 入力のサンプルレートは最大 8 倍まで（例: 384kHz → 48kHz）
        scratch.assign (static_cast<size_t> (std::max (maxBlock, 1) * 8 * 2 + 64), 0.0f);
        maxOut = std::max (maxBlock, 1);
        resync = true;
        active.store (true, std::memory_order_release);
    }

    void stop() noexcept { active.store (false, std::memory_order_release); }

    // n 標本を出す。溜まっていない間（始め、メインが止まったとき）は無音にして false
    bool pull (float* out, int n) noexcept
    {
        auto silence = [&] { std::fill (out, out + n, 0.0f); return false; };
        const double fsIn = rateIn.load (std::memory_order_relaxed);
        if (fsIn <= 0.0 || rateOut <= 0.0 || n > maxOut)
            return silence();
        if (resync || fsIn != lastInRate)
        {
            // 始めとサンプルレートが変わったときは、溜まっていた古い音を捨てて、溜め直す
            readPos.store (writePos.load (std::memory_order_acquire), std::memory_order_release);
            lastInRate = fsIn;
            primed = false;
            resync = false;
        }

        const double base = fsIn / rateOut;
        const double target = 2.0 * lastPush.load (std::memory_order_relaxed) + n * base + kMarginSec * fsIn;
        const int64_t r = readPos.load (std::memory_order_relaxed);
        const double fill = static_cast<double> (writePos.load (std::memory_order_acquire) - r);
        if (! primed)
        {
            if (fill < target)
                return silence();
            primed = true;
            avgFill = fill;
            interpolator.reset();
            ++starts;
        }
        const double alpha = std::min (1.0, n / (rateOut * kAverageSec));
        avgFill += (fill - avgFill) * alpha;
        const double correction = 1.0 + std::clamp ((avgFill - target) / fsIn * kGain, -kMaxCorrection, kMaxCorrection);
        const double speed = base * correction;
        lastSpeedRatio = correction;

        const int need = static_cast<int> (std::ceil (n * speed)) + 8;
        if (need > static_cast<int> (scratch.size()) || fill < need)
        {
            primed = false; // 足りない。溜め直す
            return silence();
        }
        for (int i = 0; i < need; ++i)
            scratch[static_cast<size_t> (i)] = ring[static_cast<size_t> ((r + i) & (kRingSize - 1))];
        const int used = interpolator.process (speed, scratch.data(), out, n);
        readPos.store (r + used, std::memory_order_release);
        lastFill = fill;
        return true;
    }

    // 試験用（読む側のスレッドから）
    int startCount() const noexcept { return starts; }    // 溜め始めた回数（1 なら途切れなし）
    double fillSamples() const noexcept { return lastFill; }
    double correction() const noexcept { return lastSpeedRatio; }

private:
    static constexpr double kMarginSec = 0.005; // 輪に余分に溜めておく分
    static constexpr double kGain = 0.2;        // 溜まり具合のずれ（秒）に対する速さの補正
    static constexpr double kMaxCorrection = 0.003;
    static constexpr double kAverageSec = 1.0;  // 溜まり具合をならす時間

    std::vector<float> ring;
    std::atomic<int64_t> writePos { 0 }, readPos { 0 };
    std::atomic<double> rateIn { 0.0 };
    std::atomic<int> lastPush { 0 };
    std::atomic<bool> active { false };

    juce::WindowedSincInterpolator interpolator;
    std::vector<float> scratch;
    double rateOut = 48000.0, lastInRate = 0.0, avgFill = 0.0, lastFill = 0.0, lastSpeedRatio = 1.0;
    int maxOut = 0, starts = 0;
    bool primed = false, resync = true;
};
