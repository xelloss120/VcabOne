// 開発用の画面の撮影ツール。WAV を流しながら、プラグインの画面を PNG に書き出す（4 段の画面を 1 枚ずつ）。
//   vcabone_shot 入力.wav 出力の頭 [キー=値 ...] [--at 秒] [--stage 0〜3]
// 出力: 出力の頭_0.png（デノイズ）〜 出力の頭_3.png（レベル）。--stage を付けると、その段だけ
// --at: 何秒流したところで撮るか（初期値 2 秒。入力が短ければ繰り返す）
// --deess: トーンの画面で、EQ の代わりにディエッサーを出して撮る
// --eq / --curve: ボイチェンの画面で、グラフを「EQ」/「可変」にして撮る
// --exe: EXE 版の上の段（オーディオ設定、モニター。モニターのデバイスは仮の一覧）で撮る
// --record 頭: 撮った後、録音（8 章 d）を 頭_in.wav / 頭_out.wav に保存する（確かめ用に、出力の全部を 頭_ref.wav にも書く）
#include "PluginProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace
{
// --exe のときのモニター（仮の一覧。音は流さない）
class FakeMonitor final : public MonitorControl
{
public:
    void push (const float*, int, double) noexcept override {}
    juce::StringArray outputNames() const override
    {
        return { juce::String::fromUTF8 ("ヘッドホン (USB Audio Device)"), juce::String::fromUTF8 ("スピーカー (Realtek(R) Audio)"),
                 "CABLE Input (VB-Audio Virtual Cable)" };
    }
    juce::String mainOutputName() const override { return "CABLE Input (VB-Audio Virtual Cable)"; }
    juce::String selection() const override { return sel; }
    void select (const juce::String& s) override { sel = s; }
    int listVersion() const override { return 1; }
    juce::String status() const override { return {}; }
    juce::String sel = juce::String::fromUTF8 ("ヘッドホン (USB Audio Device)");
};
} // namespace

static int run (int argc, char** argv)
{
    if (argc < 3)
    {
        std::printf ("usage: vcabone_shot in.wav outprefix [key=value ...] [--at seconds] [--stage n]\n");
        return 1;
    }
    juce::ScopedJuceInitialiser_GUI gui;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const juce::File inFile { juce::String (juce::CharPointer_UTF8 (argv[1])) };
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (inFile));
    if (reader == nullptr)
    {
        std::printf ("cannot read %s\n", argv[1]);
        return 1;
    }
    const double fs = reader->sampleRate;
    const int len = static_cast<int> (reader->lengthInSamples);
    juce::AudioBuffer<float> input (static_cast<int> (reader->numChannels), len);
    reader->read (&input, 0, len, 0, true, true);

    double at = 2.0;
    int onlyStage = -1;
    juce::String recordBase;
    FakeMonitor fakeMonitor;
    auto processor = std::make_unique<VcabOneProcessor>();
    for (int i = 3; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--at" && i + 1 < argc)
        {
            at = std::stod (argv[++i]);
            continue;
        }
        if (a == "--deess") // トーンの画面でディエッサーを出す
        {
            processor->tone.showDeess = true;
            continue;
        }
        if (a == "--eq") // ボイチェンの画面でグラフを「EQ」にする
        {
            processor->shift.eqView = true;
            continue;
        }
        if (a == "--curve") // ボイチェンの画面でグラフを「可変」にする
        {
            processor->shift.curveView = true;
            continue;
        }
        if (a == "--exe")
        {
            processor->openAudioSettings = [] {};
            processor->monitor.store (&fakeMonitor);
            continue;
        }
        if (a == "--record" && i + 1 < argc)
        {
            recordBase = juce::String (juce::CharPointer_UTF8 (argv[++i]));
            continue;
        }
        if (a == "--stage" && i + 1 < argc)
        {
            onlyStage = std::stoi (argv[++i]);
            continue;
        }
        const auto eq = a.find ('=');
        auto* param = eq == std::string::npos ? nullptr
                                              : dynamic_cast<juce::RangedAudioParameter*> (processor->state().getParameter (a.substr (0, eq)));
        if (param == nullptr)
        {
            std::printf ("unknown argument: %s\n", a.c_str());
            return 1;
        }
        param->setValueNotifyingHost (param->convertTo0to1 (std::stof (a.substr (eq + 1))));
    }

    constexpr int kBlock = 256;
    processor->setPlayConfigDetails (2, 2, fs, kBlock);
    processor->prepareToPlay (fs, kBlock);

    juce::AudioBuffer<float> block (2, kBlock);
    juce::MidiBuffer midi;
    std::vector<float> allOut; // --record のときの確かめ用
    int pos = 0;
    const int perTick = static_cast<int> (fs / 60.0);
    auto play = [&] (double seconds)
    {
        const int total = pos + static_cast<int> (seconds * fs);
        while (pos < total)
        {
            for (int done = 0; done < perTick; done += kBlock)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < kBlock; ++i)
                        block.setSample (c, i, input.getSample (std::min (c, input.getNumChannels() - 1), (pos + i) % len));
                processor->processBlock (block, midi);
                if (recordBase.isNotEmpty())
                    allOut.insert (allOut.end(), block.getReadPointer (0), block.getReadPointer (0) + kBlock);
                pos += kBlock;
            }
            juce::MessageManager::getInstance()->runDispatchLoopUntil (16);
        }
    };

    for (int s = 0; s < vcab::one::kNumStages; ++s)
    {
        if (onlyStage >= 0 && s != onlyStage)
            continue;
        processor->shownStage = s;
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor->createEditor());
        editor->setVisible (true);
        play (at);
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        const juce::File outFile { juce::String (juce::CharPointer_UTF8 (argv[2])) + "_" + juce::String (s) + ".png" };
        outFile.deleteFile();
        juce::FileOutputStream out (outFile);
        juce::PNGImageFormat png;
        if (! out.openedOk() || ! png.writeImageToStream (image, out))
        {
            std::printf ("cannot write %s\n", outFile.getFullPathName().toRawUTF8());
            return 1;
        }
    }

    if (recordBase.isNotEmpty())
    {
        auto take = processor->recorder.take();
        if (take == nullptr)
        {
            std::printf ("nothing recorded\n");
            return 1;
        }
        std::printf ("processed %d samples, take %d samples (start %d)\n", pos, take->length(), take->start);
        bool finished = false, ok = false;
        processor->recorder.save (take, juce::File (recordBase), [&] (bool r, juce::String error)
        {
            finished = true;
            ok = r;
            if (! r)
                std::printf ("%s\n", error.toRawUTF8());
        });
        while (! finished)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        juce::AudioBuffer<float> ref (1, static_cast<int> (allOut.size()));
        std::copy (allOut.begin(), allOut.end(), ref.getWritePointer (0));
        juce::File (recordBase + "_ref.wav").deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (juce::File (recordBase + "_ref.wav"));
        auto options = juce::AudioFormatWriterOptions().withSampleRate (fs).withNumChannels (1).withBitsPerSample (32)
                           .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream, options));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (ref, 0, ref.getNumSamples()))
            return 1;
        return ok ? 0 : 1;
    }
    return 0;
}

// Windows ではコマンドラインの引数を UTF-8 にして渡す（日本語のファイル名を読めるように）
#ifdef _WIN32
int wmain (int argc, wchar_t** wargv)
{
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i)
        args.push_back (juce::String (wargv[i]).toStdString());
    std::vector<char*> ptrs;
    for (auto& a : args)
        ptrs.push_back (a.data());
    return run (argc, ptrs.data());
}
#else
int main (int argc, char** argv)
{
    return run (argc, argv);
}
#endif
