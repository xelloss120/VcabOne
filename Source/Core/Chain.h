// 4 段の処理（3 章）: デノイズ → ボイチェン → トーン → レベル。
// 入力チャンネルの選択（InputSelector）と全体のバイパスは、この外（プラグインの側）で行う。ここは 1 チャンネルを受け取り、1 チャンネルを返す。
// 段のオン/オフ:
//   - デノイズ・トーン・レベルは、各 Engine のバイパス（中の処理を続けたまま 10ms で切り替える）
//   - ボイチェンは、Engine が返す「遅延の分だけ遅らせた入力」と出力を、One の側で 10ms でつなぐ
// 試聴（5.3）: デノイズの「抑制ノイズ試聴」とトーンの「削った音だけを聞く」は、その段の音を後段を通さずに、
//   全体の遅延の分遅らせて出す（10ms でつなぐ）。同時に 1 つだけにするのは、呼ぶ側の役目（両方なら、デノイズを出す）。
// ゲートの先読み（8 章 a）: レベルのゲートの判定を、デノイズの後の音で行う。この音はレベルの入口よりボイチェンの遅延の分だけ
//   先にあるので、「ボイチェンの遅延 − アタック」だけ遅らせて渡し、アタックの分だけ早く開け始める。閉じる時刻は変えないよう、
//   ホールドを同じだけ延ばす。ボイチェンの遅延が 0 のとき（遅延モード 0ms）は、先読みできる分がないので、遅らせず延ばさず渡す。
// JUCE には依存しない。音の処理のスレッドでメモリを確保しない。
#pragma once

#include "DelayLine.h"
#include "OneParams.h"

#include <denoise/Source/Core/Engine.h>
#include <eq/Source/Core/Engine.h>
#include <level/Source/Core/Engine.h>
#include <shift/Source/Core/Engine.h>

#include <vector>

namespace vcab::one
{

class Chain
{
public:
    // 設定は Engine の作りに合わせて、prepare の前（トーン・レベル）か後（ボイチェン）に渡す（単体の処理ツールと同じ順）
    void prepare (double sampleRate, int maxBlockSize, const Values& v);

    // 画面のグラフ用に、段の間の音を写す先（どれも nullptr なら写さない。長さは n 以上）
    struct Taps
    {
        float* afterDenoise = nullptr; // デノイズの後（ボイチェンの入力）
        float* afterShift = nullptr;   // ボイチェンの後（オン/オフのつなぎの後。トーンの入力）
        float* afterTone = nullptr;    // トーンの後（レベルの入力）
    };

    // data: 1 チャンネルの入力を受け取り、出力に書き換える。n は maxBlockSize 以下
    void process (float* data, int n, const Values& v, const Taps* taps = nullptr);

    // 全体の遅延（ボイチェン ＋ リミッターの先読み）。段のオン/オフでは変わらず、ボイチェンの探索下限・遅延モードと、リミッターの「先読み」で変わる
    int latency() const { return shEngine.latencySamples() + lvEngine.latency(); }

    // 削った音だけを聞く（トーン。設定には保存しない）
    void setToneListen (bool on) { toneListen = on; }

    // 各段（画面・学習・処理ツール用）
    denoise::Engine& denoiseEngine() { return dnEngine; }
    shift::Engine& shiftEngine() { return shEngine; }
    tone::Engine& toneEngine() { return tnEngine; }
    level::Engine& levelEngine() { return lvEngine; }
    double sampleRate() const { return fs; }

private:
    denoise::Engine dnEngine;
    shift::Engine shEngine;
    tone::Engine tnEngine;
    level::Engine lvEngine;

    double fs = 48000.0;
    int maxBlock = 0;
    std::vector<float> shiftOut, shiftDry;
    std::vector<float> gateDetect; // ゲートの先読み用の判定の音
    int gateExtraHold = 0;

    // 試聴の音を遅らせる（デノイズの後の音、トーンの後の音）。デノイズの後の音は、ゲートの先読みにも使う
    DelayLine denoiseLine, toneLine;

    bool toneListen = false;
    bool firstBlock = true;
    // 10ms の直線のつなぎ（ボイチェンのオン/オフ、試聴の 2 つ）
    float shiftMix = 1.0f, denoiseListenMix = 0.0f, toneListenMix = 0.0f, mixStep = 0.002f;

    void applySettings (const tone::Settings&, const level::Settings&, const Values& v);
    void mixShift (float* data, int n, bool on);                             // ボイチェンと、そのオン/オフのつなぎ
    const float* prepareGateDetect (int n, bool lookahead, float attackMs);  // ゲートの判定の音（先読みしないなら nullptr）
    void mixListen (float* data, int n, bool listenDenoise, bool listenTone); // 試聴のつなぎ
};

} // namespace vcab::one
