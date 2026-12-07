#include "Chain.h"

#include <algorithm>
#include <cmath>

namespace vcab::one
{

void Chain::prepare (double sampleRate, int maxBlockSize, const Values& v)
{
    fs = sampleRate;
    maxBlock = std::max (maxBlockSize, 1);

    dnEngine.prepare (fs, maxBlock);
    shEngine.prepare (fs, maxBlock);
    shEngine.setSettings (shift::Settings::fromValues (v.sh));
    tnEngine.setSettings (tone::Settings::fromValues (v.tn));
    tnEngine.setListenRemoved (toneListen);
    tnEngine.prepare (fs, maxBlock);
    lvEngine.setSettings (level::Settings::fromValues (v.lv));
    lvEngine.prepare (fs, maxBlock);

    shiftOut.assign (static_cast<size_t> (maxBlock), 0.0f);
    shiftDry.assign (static_cast<size_t> (maxBlock), 0.0f);
    gateDetect.assign (static_cast<size_t> (maxBlock), 0.0f);
    gateExtraHold = 0;
    lvEngine.setGateExtraHold (0);
    // 遅延は一番長くて約 61ms（探索下限 40Hz ＋ リミッター）。余裕を見て 0.25 秒と塊の分
    const int ring = nextPow2 (static_cast<int> (fs * 0.25) + maxBlock);
    denoiseRing.assign (static_cast<size_t> (ring), 0.0f);
    toneRing.assign (static_cast<size_t> (ring), 0.0f);
    ringMask = ring - 1;
    ringPos = 0;
    mixStep = static_cast<float> (1.0 / (0.010 * fs));
    firstBlock = true;
}

void Chain::applySettings (const tone::Settings& tn, const level::Settings& lv, const Values& v)
{
    // 単体のプラグインと同じく、塊ごとに渡す（値が変わっていなければ音は変わらない）
    shEngine.setSettings (shift::Settings::fromValues (v.sh));
    tnEngine.setSettings (tn);
    tnEngine.setListenRemoved (toneListen);
    lvEngine.setSettings (lv);
}

void Chain::process (float* data, int n, const Values& v, const Taps* taps)
{
    if (n <= 0)
        return;
    const auto tn = tone::Settings::fromValues (v.tn);
    const auto lv = level::Settings::fromValues (v.lv);
    applySettings (tn, lv, v);

    const bool shiftOn = v.on[static_cast<size_t> (Stage::shift)];
    // 試聴はその段がオンのときだけ（オフの段は素通しなので、試聴の音もない。単体でもバイパスが勝つ）
    const bool listenDenoise = v.on[static_cast<size_t> (Stage::denoise)] && v.dn.on (denoise::P::noiseOnly);
    const bool listenTone = ! listenDenoise && toneListen && v.on[static_cast<size_t> (Stage::tone)] && tn.deess.on;
    if (firstBlock)
    {
        shiftMix = shiftOn ? 1.0f : 0.0f;
        denoiseListenMix = listenDenoise ? 1.0f : 0.0f;
        toneListenMix = listenTone ? 1.0f : 0.0f;
        firstBlock = false;
    }

    // デノイズ
    dnEngine.process (data, n, v.dn);
    for (int i = 0; i < n; ++i)
        denoiseRing[static_cast<size_t> ((ringPos + i) & ringMask)] = data[i];
    if (taps != nullptr && taps->afterDenoise != nullptr)
        std::copy (data, data + n, taps->afterDenoise);

    // ボイチェン（オフでも処理は続け、遅らせた入力とつなぐ）
    const float* in[1] = { data };
    shEngine.process (in, 1, shiftOut.data(), n, shiftDry.data());
    const float shiftTarget = shiftOn ? 1.0f : 0.0f;
    for (int i = 0; i < n; ++i)
    {
        shiftMix += std::clamp (shiftTarget - shiftMix, -mixStep, mixStep);
        const size_t k = static_cast<size_t> (i);
        if (shiftMix >= 1.0f)
            data[i] = shiftOut[k];
        else if (shiftMix <= 0.0f)
            data[i] = shiftDry[k];
        else
            data[i] = shiftDry[k] + (shiftOut[k] - shiftDry[k]) * shiftMix;
    }

    if (taps != nullptr && taps->afterShift != nullptr)
        std::copy (data, data + n, taps->afterShift);

    // トーン
    tnEngine.process (data, n);
    for (int i = 0; i < n; ++i)
        toneRing[static_cast<size_t> ((ringPos + i) & ringMask)] = data[i];
    if (taps != nullptr && taps->afterTone != nullptr)
        std::copy (data, data + n, taps->afterTone);

    // レベル（ゲートの先読みのときは、デノイズの後の音を「ボイチェンの遅延 − アタック」遅らせて判定に渡す）
    int extraHold = 0;
    if (v.gateLookahead)
    {
        const int shiftDelay = shEngine.latencySamples();
        const auto attackMs = lv.gate.attackMs;
        extraHold = std::clamp (static_cast<int> (std::lround (attackMs * 0.001 * fs)), 0, shiftDelay);
        const int delay = shiftDelay - extraHold;
        for (int i = 0; i < n; ++i)
            gateDetect[static_cast<size_t> (i)] = denoiseRing[static_cast<size_t> ((ringPos + i - delay) & ringMask)];
    }
    if (extraHold != gateExtraHold)
    {
        gateExtraHold = extraHold;
        lvEngine.setGateExtraHold (extraHold);
    }
    lvEngine.process (data, n, v.gateLookahead ? gateDetect.data() : nullptr);

    // 試聴: その段の音を、全体の遅延にそろえて出す
    const int toneDelay = lvEngine.latency();
    const int denoiseDelay = shEngine.latencySamples() + toneDelay;
    const float denoiseTarget = listenDenoise ? 1.0f : 0.0f;
    const float toneTarget = listenTone ? 1.0f : 0.0f;
    if (denoiseListenMix != 0.0f || toneListenMix != 0.0f || denoiseTarget != 0.0f || toneTarget != 0.0f)
        for (int i = 0; i < n; ++i)
        {
            denoiseListenMix += std::clamp (denoiseTarget - denoiseListenMix, -mixStep, mixStep);
            toneListenMix += std::clamp (toneTarget - toneListenMix, -mixStep, mixStep);
            const int64_t t = ringPos + i;
            const float d = denoiseRing[static_cast<size_t> ((t - denoiseDelay) & ringMask)];
            const float e = toneRing[static_cast<size_t> ((t - toneDelay) & ringMask)];
            data[i] = data[i] * (1.0f - denoiseListenMix - toneListenMix) + d * denoiseListenMix + e * toneListenMix;
        }
    ringPos += n;
}

} // namespace vcab::one
