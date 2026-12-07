// vcabone_render: 開発用の WAV 処理ツール（11 章）
//
// WAV を読み込み、プラグインと同じ Chain（デノイズ → ボイチェン → トーン → レベル）で小さな塊ずつ処理して、WAV で書き出す。
// 入力の後ろに全体の遅延の分の無音を足して処理する（出力は入力より遅延の分長い。--align で頭の遅延を削る）。
//
// 使い方の例:
//   vcabone_render --in voice.wav --out out.wav
//   vcabone_render --in voice.wav --out out.wav --set sh_pitch=7 --set lv_on=0
//   vcabone_render --in voice.wav --out out.wav --set-at 5 dn_on=0
//   vcabone_render --list   （パラメータの一覧）
#include "../../Source/Core/Chain.h"
#include "../../Source/Core/InputSelector.h"
#include "../Common/WavFile.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#if JUCE_WINDOWS
extern "C" __declspec (dllimport) int __stdcall SetConsoleOutputCP (unsigned int);
#endif

namespace
{

void printUsage()
{
    std::cout <<
        "vcabone_render - VcabOne の開発用 WAV 処理ツール\n"
        "\n"
        "  --in <file.wav>          入力の WAV（2ch なら input_channel に従って選ぶ。初期値は自動）\n"
        "  --out <file.wav>         出力の WAV（32 ビット浮動小数点、モノラル）\n"
        "  --set <key>=<値>         パラメータを指定（複数可）。キーは段の頭付き（dn_・sh_・tn_・lv_）。choice と on/off は番号\n"
        "  --set-at <秒> <key>=<値> その時刻からパラメータを変える（複数可。その時刻で塊を区切る）\n"
        "  --block <サンプル数>    処理する塊の大きさ（初期値 128）\n"
        "  --align                  出力の頭から全体の遅延の分を削り、入力と同じ長さ・同じ時刻にする\n"
        "  --tone-listen            トーンの「削った音だけを聞く」\n"
        "  --learn <始め>:<終わり>  この間（秒）、デノイズの学習ボタンを押したことにする\n"
        "  --realtime               実際の時間の速さで処理する（デノイズの声の判定を、プラグインと同じく別のスレッドで動かす。負荷の確かめ用）\n"
        "  --list                   パラメータの一覧を表示\n";
}

bool parseNumber (const std::string& str, double& value)
{
    if (str.empty())
        return false;
    char* end = nullptr;
    value = std::strtod (str.c_str(), &end);
    return end == str.c_str() + str.size() && std::isfinite (value);
}

struct Change
{
    int64_t at;
    std::string key;
    float value;
};

} // namespace

int main (int argc, char* argv[])
{
#if JUCE_WINDOWS
    SetConsoleOutputCP (65001); // UTF-8
#endif
    std::string inPath, outPath;
    int block = 128;
    bool align = false, toneListen = false, realtime = false;
    double learnFrom = -1, learnTo = -1;
    vcab::one::Values values;
    std::vector<std::pair<double, std::pair<std::string, float>>> changeArgs;

    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? std::string (argv[++i]) : std::string(); };
        auto number = [&] (const std::string& text, double& value)
        {
            if (parseNumber (text, value))
                return true;
            std::cerr << "数として読めません: " << a << " " << text << "\n";
            return false;
        };
        auto keyValue = [&] (const std::string& kv, std::string& key, float& value)
        {
            const auto eq = kv.find ('=');
            double v = 0;
            if (eq == std::string::npos || ! number (kv.substr (eq + 1), v))
            {
                std::cerr << "キー=値 の形で指定してください: " << kv << "\n";
                return false;
            }
            key = kv.substr (0, eq);
            value = static_cast<float> (v);
            // 知らないキーと範囲の外の値は、ここで止める（試しに写しへ入れて確かめる）
            vcab::one::Values probe;
            std::string error;
            if (! vcab::one::setByKey (probe, key, value, error))
            {
                std::cerr << error << "\n";
                return false;
            }
            return true;
        };

        if (a == "--in") inPath = next();
        else if (a == "--out") outPath = next();
        else if (a == "--align") align = true;
        else if (a == "--tone-listen") toneListen = true;
        else if (a == "--realtime") realtime = true;
        else if (a == "--block")
        {
            double v = 0;
            if (! number (next(), v) || v < 1 || v > 1 << 20 || v != std::floor (v))
            {
                std::cerr << "--block は 1 以上の整数\n";
                return 1;
            }
            block = static_cast<int> (v);
        }
        else if (a == "--learn")
        {
            const auto v = next();
            const auto colon = v.find (':');
            if (colon == std::string::npos || ! number (v.substr (0, colon), learnFrom) || ! number (v.substr (colon + 1), learnTo))
                return 1;
        }
        else if (a == "--list")
        {
            for (const auto& k : vcab::one::listKeys())
                std::cout << k.key << "  " << k.detail << "  " << k.name << "\n";
            return 0;
        }
        else if (a == "--set")
        {
            std::string key, error;
            float value = 0;
            if (! keyValue (next(), key, value))
                return 1;
            vcab::one::setByKey (values, key, value, error);
        }
        else if (a == "--set-at")
        {
            double at = 0;
            if (! number (next(), at) || at < 0)
                return 1;
            std::string key;
            float value = 0;
            if (! keyValue (next(), key, value))
                return 1;
            changeArgs.push_back ({ at, { key, value } });
        }
        else
        {
            printUsage();
            return a == "--help" ? 0 : 1;
        }
    }
    if (inPath.empty() || outPath.empty())
    {
        printUsage();
        return 1;
    }

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (juce::File (juce::String (juce::CharPointer_UTF8 (inPath.c_str())))));
    if (reader == nullptr)
    {
        std::cerr << "読み込めません: " << inPath << "\n";
        return 1;
    }
    const double fs = reader->sampleRate;
    if (reader->lengthInSamples <= 0 || reader->lengthInSamples > (1 << 30) || reader->numChannels <= 0)
    {
        std::cerr << "長さかチャンネル数が扱えない WAV です: " << inPath << "\n";
        return 1;
    }
    const int len = static_cast<int> (reader->lengthInSamples);
    const int numCh = std::min (static_cast<int> (reader->numChannels), 2);
    juce::AudioBuffer<float> input (static_cast<int> (reader->numChannels), len);
    reader->read (&input, 0, len, 0, true, true);

    std::vector<Change> changes;
    for (const auto& c : changeArgs)
        changes.push_back ({ static_cast<int64_t> (std::llround (c.first * fs)), c.second.first, c.second.second });
    std::stable_sort (changes.begin(), changes.end(), [] (const Change& x, const Change& y) { return x.at < y.at; });

    vcab::one::Chain chain;
    chain.setToneListen (toneListen);
    chain.prepare (fs, block, values);
    chain.denoiseEngine().setRealtime (realtime);
    vcab::one::InputSelector selector;
    selector.prepare (fs);

    const int latency = chain.latency();
    const int total = len + latency;
    std::vector<float> out (static_cast<size_t> (total), 0.0f);
    std::vector<float> zeros (static_cast<size_t> (block), 0.0f), tail[2];
    for (auto& t : tail)
        t.assign (static_cast<size_t> (block), 0.0f);

    const int learnStart = learnFrom >= 0 ? static_cast<int> (learnFrom * fs) : -1;
    const int learnStop = learnTo >= 0 ? static_cast<int> (learnTo * fs) : -1;
    std::vector<std::pair<double, int>> blockSecs; // { 処理の時間, 塊の頭 }
    blockSecs.reserve (static_cast<size_t> (total / block) + 16);
    juce::ScopedNoDenormals noDenormals;
    const auto start = std::chrono::steady_clock::now();
    size_t nextChange = 0;
    for (int pos = 0, n = 0; pos < total; pos += n)
    {
        while (nextChange < changes.size() && changes[nextChange].at <= pos)
        {
            std::string error;
            vcab::one::setByKey (values, changes[nextChange].key, changes[nextChange].value, error);
            ++nextChange;
        }
        n = std::min (block, total - pos);
        if (nextChange < changes.size())
            n = static_cast<int> (std::min<int64_t> (n, changes[nextChange].at - pos));
        if (learnStart >= 0 && pos <= learnStart && learnStart < pos + n)
            chain.denoiseEngine().requestLearning (true);
        if (learnStop >= 0 && pos <= learnStop && learnStop < pos + n)
            chain.denoiseEngine().requestLearning (false);

        // 入力（終わりより後は無音）
        const float* chans[2] = { zeros.data(), zeros.data() };
        for (int c = 0; c < numCh; ++c)
        {
            if (pos + n <= len)
                chans[c] = input.getReadPointer (c) + pos;
            else if (pos < len)
            {
                std::fill (tail[c].begin(), tail[c].end(), 0.0f);
                std::copy (input.getReadPointer (c) + pos, input.getReadPointer (c) + len, tail[c].begin());
                chans[c] = tail[c].data();
            }
        }
        float* dst = out.data() + pos;
        selector.process (chans, numCh, n, values.inputChannel, dst);

        const auto t0 = std::chrono::steady_clock::now();
        chain.process (dst, n, values);
        blockSecs.push_back ({ std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count(), pos });
        if (realtime)
            std::this_thread::sleep_until (start + std::chrono::microseconds (static_cast<int64_t> ((pos + n) * 1.0e6 / fs)));
    }
    const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
    double busy = 0.0;
    for (const auto& b : blockSecs)
        busy += b.first;
    std::cout << "処理: " << total / fs << " 秒の音を " << (realtime ? busy : seconds) << " 秒で（実時間の "
              << 100.0 * (realtime ? busy : seconds) / (total / fs) << "%）\n";
    // 重い塊（予算は塊の長さ）
    auto sorted = blockSecs;
    std::sort (sorted.begin(), sorted.end());
    const double blockMs = block / fs * 1.0e3;
    const auto over = std::count_if (sorted.begin(), sorted.end(), [&] (const std::pair<double, int>& b) { return b.first * 1.0e3 > blockMs; });
    std::cout << "塊の処理の時間: 一番重い " << sorted.back().first * 1.0e3 << " ms（" << sorted.back().second / fs << " 秒）、99.9% 点 "
              << sorted[static_cast<size_t> (0.999 * static_cast<double> (sorted.size() - 1))].first * 1.0e3 << " ms、予算 " << blockMs
              << " ms を超えた塊 " << over << " / " << sorted.size() << "\n";
    std::cout << "遅延: " << latency << " サンプル\n";

    const float* p = out.data() + (align ? latency : 0);
    const int outLen = align ? len : total;
    if (! tools::writeMonoWav (juce::File (juce::String (juce::CharPointer_UTF8 (outPath.c_str()))), p, outLen, fs))
    {
        std::cerr << "書き出せません: " << outPath << "\n";
        return 1;
    }
    return 0;
}
