// モニター（DriftResampler）の試験ツール（開発用）。2 つのデバイスの時計を模して、音を流す。
//   vcabone_monitortest 出力.wav 入力のレート 出力のレート 時計のずれ(ppm) [秒] [入力の塊] [出力の塊] [周波数]
// 入力は正弦波（0.5。周波数の初期値は 440Hz）。出力のレートで WAV（32 ビット浮動小数点）に書き、溜め始めた回数と、溜まり具合（ms）の幅を出す。
// 時計のずれは、出力の時計に対して入力の時計がどれだけ速いか（+100 なら、入力が 0.01% 速い）。
#include "../../Source/Standalone/DriftResampler.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <cstdio>
#include <string>

int main (int argc, char** argv)
{
    if (argc < 5)
    {
        std::printf ("usage: vcabone_monitortest out.wav inRate outRate ppm [seconds] [inBlock] [outBlock]\n");
        return 1;
    }
    const double fsIn = std::stod (argv[2]), fsOut = std::stod (argv[3]), ppm = std::stod (argv[4]);
    const double seconds = argc > 5 ? std::stod (argv[5]) : 120.0;
    const int inBlock = argc > 6 ? std::stoi (argv[6]) : 128;
    const int outBlock = argc > 7 ? std::stoi (argv[7]) : static_cast<int> (std::lround (fsOut * 0.01));
    const double freq = argc > 8 ? std::stod (argv[8]) : 440.0;

    DriftResampler r;
    r.prepare (fsOut, outBlock);
    std::vector<float> in (static_cast<size_t> (inBlock)), out (static_cast<size_t> (outBlock));
    juce::AudioBuffer<float> result (1, static_cast<int> (seconds * fsOut) + outBlock);
    int written = 0;
    int64_t inCount = 0;
    double tIn = 0.0, tOut = 0.0; // 次の塊の時刻（出力の時計で）
    const double inPeriod = inBlock / (fsIn * (1.0 + ppm * 1e-6)), outPeriod = outBlock / fsOut;
    double minFill = 1e9, maxFill = 0.0;
    constexpr double kTwoPi = 6.283185307179586;
    while (tOut < seconds)
    {
        if (tIn <= tOut)
        {
            for (int i = 0; i < inBlock; ++i)
                in[static_cast<size_t> (i)] = 0.5f * static_cast<float> (std::sin (kTwoPi * freq * static_cast<double> (inCount + i) / fsIn));
            inCount += inBlock;
            r.push (in.data(), inBlock, fsIn);
            tIn += inPeriod;
        }
        else
        {
            r.pull (out.data(), outBlock);
            if (tOut > 5.0)
            {
                minFill = std::min (minFill, r.fillSamples());
                maxFill = std::max (maxFill, r.fillSamples());
            }
            std::copy (out.begin(), out.end(), result.getWritePointer (0, written));
            written += outBlock;
            tOut += outPeriod;
        }
    }
    std::printf ("starts %d, fill %.1f..%.1f ms (after 5 s), correction %+.0f ppm\n", r.startCount(), minFill / fsIn * 1000.0,
                 maxFill / fsIn * 1000.0, (r.correction() - 1.0) * 1e6);

    juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[1])));
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    juce::WavAudioFormat wav;
    const auto options = juce::AudioFormatWriterOptions {}.withSampleRate (fsOut).withNumChannels (1).withBitsPerSample (32)
                             .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream, options));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (result, 0, written) ? 0 : 1;
}
