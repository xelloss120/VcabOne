// 音を溜めておき、遅延の分だけ前の音を読む（全体のバイパスと試聴を、処理した音の時刻にそろえるため。ゲートの先読みの判定の音も、ここから読む）。
// 遅延が変わったとき（リミッターの先読み、ボイチェンの探索下限・遅延モード）は、前の遅延の音から 10ms の直線でつなぐ。
// 使い方: 塊ごとに write で溜めてから、その塊の i 番目の標本として read (i) か at (i, 遅延) で読む。
// JUCE には依存しない。音の処理のスレッドでメモリを確保しない。
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace vcab::one
{

// 10ms の直線のつなぎで、1 標本に進む量
inline float fadeStep (double sampleRate) { return static_cast<float> (1.0 / (0.010 * sampleRate)); }

class DelayLine
{
public:
    void prepare (double sampleRate, int maxBlockSize, int delaySamples)
    {
        // 全体の遅延は一番長くて約 61ms（探索下限 40Hz ＋ リミッター）。余裕を見て 0.25 秒と塊の分。添え字を & で回すため 2 の累乗にする
        const int needed = static_cast<int> (sampleRate * 0.25) + maxBlockSize;
        int size = 1;
        while (size < needed)
            size <<= 1;
        ring.assign (static_cast<size_t> (size), 0.0f);
        mask = size - 1;
        blockStart = writePos = 0;
        step = fadeStep (sampleRate);
        jumpTo (delaySamples);
    }

    // 塊を溜める（音が聞こえていない間も溜めて、切り替えた直後から遅らせた音を出せるようにする）
    void write (const float* data, int n)
    {
        blockStart = writePos;
        for (int i = 0; i < n; ++i)
            ring[static_cast<size_t> ((blockStart + i) & mask)] = data[i];
        writePos += n;
    }

    // read の遅延を、つながずに変える（この音が聞こえていないとき）
    void jumpTo (int delaySamples)
    {
        previous = current = delaySamples;
        mix = 1.0f;
    }

    // read の遅延を、つなぎながら変える。塊の頭で呼ぶ。つないでいる途中なら、つなぎ終えてから次の塊で移る
    void moveTo (int delaySamples)
    {
        if (mix < 1.0f || delaySamples == current)
            return;
        previous = current;
        current = delaySamples;
        mix = 0.0f;
    }

    // 溜めた塊の i 番目から、今の遅延だけ前の音。つなぎが進むので、1 標本に 1 回、順に呼ぶ
    float read (int i)
    {
        const float now = at (i, current);
        if (mix >= 1.0f)
            return now;
        mix = std::min (1.0f, mix + step);
        const float before = at (i, previous);
        return before + (now - before) * mix;
    }

    // 溜めた塊の i 番目から、delaySamples だけ前の音（つなぎなし）
    float at (int i, int delaySamples) const { return ring[static_cast<size_t> ((blockStart + i - delaySamples) & mask)]; }

private:
    std::vector<float> ring;
    int64_t mask = 0, blockStart = 0, writePos = 0;
    int previous = 0, current = 0;
    float mix = 1.0f, step = 0.002f;
};

} // namespace vcab::one
