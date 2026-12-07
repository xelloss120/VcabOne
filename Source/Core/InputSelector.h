// 入力チャンネルの選択（7 章）。単体 4 つの PluginProcessor::mixToMono と同じ形（One の入口で 1 回だけ行う）。
// JUCE には依存しない。
#pragma once

#include <algorithm>
#include <cmath>

namespace vcab::one
{

class InputSelector
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        autoPower[0] = autoPower[1] = 0.0f;
        autoChannel = autoPrev = 0;
        otherLouderFor = 0;
        autoFade = 1.0f;
    }

    // in: 入力（numIn チャンネル）、choice: 0 = 自動、1 = 1ch、2 = 2ch、3 = 平均。out に 1 チャンネルを書く
    void process (const float* const* inputs, int numIn, int n, int choice, float* out)
    {
        if (numIn <= 0)
        {
            std::fill (out, out + n, 0.0f);
            return;
        }
        const float* in[2] = { inputs[0], inputs[numIn >= 2 ? 1 : 0] };
        if (numIn < 2 || choice == 1)
        {
            std::copy (in[0], in[0] + n, out);
            return;
        }
        if (choice == 2)
        {
            std::copy (in[1], in[1] + n, out);
            return;
        }
        if (choice == 3)
        {
            for (int i = 0; i < n; ++i)
                out[i] = 0.5f * (in[0][i] + in[1][i]);
            return;
        }

        // 自動: 大きいほうを使う。各チャンネルの音量を 0.3 秒でならし、もう片方が 2 秒続けて 6dB 以上大きいと、10ms でつないで切り替える
        const float a = static_cast<float> (std::exp (-n / (kAutoSmoothSeconds * fs)));
        for (int c = 0; c < 2; ++c)
        {
            double e = 0.0;
            for (int i = 0; i < n; ++i)
                e += static_cast<double> (in[c][i]) * in[c][i];
            autoPower[c] = a * autoPower[c] + (1.0f - a) * static_cast<float> (e / n);
        }
        const int other = 1 - autoChannel;
        if (autoPower[other] > autoPower[autoChannel] * kAutoSwitchRatio && autoPower[other] > 1.0e-10f)
        {
            otherLouderFor += n;
            if (otherLouderFor >= kAutoSwitchSeconds * fs)
            {
                autoPrev = autoChannel;
                autoChannel = other;
                autoFade = 0.0f;
                otherLouderFor = 0;
            }
        }
        else
            otherLouderFor = 0;

        const float fadeStep = static_cast<float> (1.0 / (kAutoFadeSeconds * fs));
        for (int i = 0; i < n; ++i)
        {
            if (autoFade < 1.0f)
            {
                out[i] = autoFade * in[autoChannel][i] + (1.0f - autoFade) * in[autoPrev][i];
                autoFade = std::min (1.0f, autoFade + fadeStep);
            }
            else
                out[i] = in[autoChannel][i];
        }
    }

    int autoChannelInUse() const { return autoChannel; } // 自動のときに使っているチャンネル（0 = 1ch、1 = 2ch）

private:
    static constexpr double kAutoSmoothSeconds = 0.3;  // 各チャンネルの音量のならし
    static constexpr double kAutoSwitchSeconds = 2.0;  // もう片方が大きい状態がこれだけ続いたら切り替える
    static constexpr float kAutoSwitchRatio = 3.98f;   // 6dB（パワー）
    static constexpr double kAutoFadeSeconds = 0.010;  // 切り替えのつなぎ

    double fs = 48000.0;
    float autoPower[2] { 0.0f, 0.0f };
    int autoChannel = 0, autoPrev = 0;
    int otherLouderFor = 0;
    float autoFade = 1.0f; // 前のチャンネルから今のチャンネルへのつなぎ（1 で今だけ）
};

} // namespace vcab::one
