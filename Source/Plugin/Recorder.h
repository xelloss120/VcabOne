// 録音（8 章 d）。直近 30 秒の入力（素の音。入力チャンネルを選ぶ前の全チャンネル）と出力を、ボタン 1 つで WAV に保存する。
// 入力の片方のチャンネルがほぼ使われていない（もう片方より 40dB 以上小さい）ときは、使っている側の音をそちらにも写す。
// 後から消す想定の確かめ用の機能なので、ここにまとめる（プロセッサと画面からは、数か所で呼ぶだけ）。
//   - 音の処理のスレッド: 輪に書くだけ（確保もロックもしない）
//   - 画面のスレッド: 押した瞬間に輪を写し取り（take）、保存先を聞いた後、別のスレッドで WAV に書く（save）
//   - 保存先は毎回ダイアログで指定する（勝手な場所には置かない）。前回の場所を、EXE と VST3 で共通の設定ファイルに覚える
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

class Recorder
{
public:
    static constexpr double kSeconds = 30.0;

    Recorder();
    ~Recorder();

    // 音が止まっている間に呼ぶ（prepareToPlay）。輪を確保し、録った分を捨てる
    void prepare (double sampleRate, int maxBlockSize);

    // 音の処理のスレッド。入力は出力を書く前に（同じバッファなので）、出力の後に writeOutput で n 標本を確定する
    void writeInput (const float* const* in, int numIn, int n) noexcept;
    void writeOutput (const float* out, int n) noexcept;

    // 写し取った音
    struct Take
    {
        double sampleRate = 48000.0;
        juce::AudioBuffer<float> input, output; // input は 0〜2 チャンネル、output は 1 チャンネル
        int start = 0;                          // 使う所の頭（写している間に上書きされたかもしれない古い側を飛ばす）
        int length() const { return output.getNumSamples() - start; }
    };

    // 画面のスレッド。直近の分（最大 30 秒）を写し取る。まだ何も録っていなければ nullptr
    std::shared_ptr<Take> take();

    // 画面のスレッド。base の名前の後ろに _in / _out を付けた WAV（32 ビット浮動小数点）を、別のスレッドで書く。
    // done は書き終わった後、画面のスレッドで呼ぶ（失敗したら、その理由）
    void save (std::shared_ptr<Take>, const juce::File& base, std::function<void (bool ok, juce::String error)> done);

    static juce::File inFile (const juce::File& base) { return base.getSiblingFile (base.getFileName() + "_in.wav"); }
    static juce::File outFile (const juce::File& base) { return base.getSiblingFile (base.getFileName() + "_out.wav"); }

    // 前回保存した場所（まだなければ、ドキュメント）
    static juce::File lastFolder();
    static void setLastFolder (const juce::File&);

private:
    juce::SpinLock bufferLock; // prepare と take の間だけ（音の処理のスレッドは取らない）
    std::vector<float> ring[3]; // 入力 1ch、入力 2ch、出力
    int64_t capacity = 0;
    int64_t keep = 0; // 写し取る長さ（30 秒）
    int maxBlock = 0;
    double rate = 48000.0;
    std::atomic<int64_t> written { 0 };
    std::atomic<int> inChannels { 0 };
    juce::ThreadPool writer;
};
