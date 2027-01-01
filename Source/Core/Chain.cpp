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
    denoiseLine.prepare (fs, maxBlock, latency());
    toneLine.prepare (fs, maxBlock, lvEngine.latency());
    mixStep = fadeStep (fs);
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
    denoiseLine.write (data, n);
    if (taps != nullptr && taps->afterDenoise != nullptr)
        std::copy (data, data + n, taps->afterDenoise);

    // ボイチェン
    mixShift (data, n, shiftOn);
    if (taps != nullptr && taps->afterShift != nullptr)
        std::copy (data, data + n, taps->afterShift);

    // トーン
    tnEngine.process (data, n);
    toneLine.write (data, n);
    if (taps != nullptr && taps->afterTone != nullptr)
        std::copy (data, data + n, taps->afterTone);

    // レベル
    const float* detect = prepareGateDetect (n, v.gateLookahead, lv.gate.attackMs);
    lvEngine.process (data, n, detect);

    mixListen (data, n, listenDenoise, listenTone);
}

// オフでも処理は続け、遅らせた入力とつなぐ
void Chain::mixShift (float* data, int n, bool on)
{
    const float* in[1] = { data };
    shEngine.process (in, 1, shiftOut.data(), n, shiftDry.data());
    const float target = on ? 1.0f : 0.0f;
    for (int i = 0; i < n; ++i)
    {
        shiftMix += std::clamp (target - shiftMix, -mixStep, mixStep);
        const size_t k = static_cast<size_t> (i);
        if (shiftMix >= 1.0f)
            data[i] = shiftOut[k];
        else if (shiftMix <= 0.0f)
            data[i] = shiftDry[k];
        else
            data[i] = shiftDry[k] + (shiftOut[k] - shiftDry[k]) * shiftMix;
    }
}

// デノイズの後の音を「ボイチェンの遅延 − アタック」だけ遅らせて渡し、アタックの分だけ早く開け始める（8.1.1）。
// 先読みはボイチェンの遅延までなので、遅延モードが 0ms なら先読みなし（判定の音は同じ）
const float* Chain::prepareGateDetect (int n, bool lookahead, float attackMs)
{
    const int shiftDelay = shEngine.latencySamples();
    const int ahead = lookahead ? std::clamp (static_cast<int> (std::lround (attackMs * 0.001 * fs)), 0, shiftDelay) : 0;
    if (ahead != gateExtraHold)
    {
        gateExtraHold = ahead;
        lvEngine.setGateExtraHold (ahead);
    }
    if (! lookahead)
        return nullptr;
    for (int i = 0; i < n; ++i)
        gateDetect[static_cast<size_t> (i)] = denoiseLine.at (i, shiftDelay - ahead);
    return gateDetect.data();
}

// 試聴: その段の音を、全体の遅延にそろえて出す
void Chain::mixListen (float* data, int n, bool listenDenoise, bool listenTone)
{
    const float denoiseTarget = listenDenoise ? 1.0f : 0.0f;
    const float toneTarget = listenTone ? 1.0f : 0.0f;
    if (denoiseListenMix == 0.0f && toneListenMix == 0.0f && ! listenDenoise && ! listenTone)
    {
        denoiseLine.jumpTo (latency());
        toneLine.jumpTo (lvEngine.latency());
        return;
    }
    denoiseLine.moveTo (latency());
    toneLine.moveTo (lvEngine.latency());
    for (int i = 0; i < n; ++i)
    {
        denoiseListenMix += std::clamp (denoiseTarget - denoiseListenMix, -mixStep, mixStep);
        toneListenMix += std::clamp (toneTarget - toneListenMix, -mixStep, mixStep);
        const float d = denoiseLine.read (i);
        const float t = toneLine.read (i);
        data[i] = data[i] * (1.0f - denoiseListenMix - toneListenMix) + d * denoiseListenMix + t * toneListenMix;
    }
}

} // namespace vcab::one
