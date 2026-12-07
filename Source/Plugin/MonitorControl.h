// EXE のモニター（出力の音を、別の出力デバイスにも流す。Windows の「このデバイスを聴く」と同じこと）の口。
// プロセッサと画面はこの口だけを知る。中身は EXE の外枠（Source/Standalone/MonitorOutput）が持ち、VST3 では nullptr のまま。
#pragma once

#include <juce_core/juce_core.h>

class MonitorControl
{
public:
    virtual ~MonitorControl() = default;

    // 選んだ先が「Windows の既定のデバイス」のときの値
    static constexpr const char* kDefault = "*default*";

    // 音の処理のスレッド: 出力の音（1 チャンネル）を渡す
    virtual void push (const float* data, int n, double sampleRate) noexcept = 0;

    // 画面のスレッド
    virtual juce::StringArray outputNames() const = 0; // 出力デバイスの名前（先頭が Windows の既定）
    virtual juce::String mainOutputName() const = 0;   // メインの出力と同じデバイスの名前（比べられないときは空）
    virtual juce::String selection() const = 0;        // 空ならモニターなし、kDefault なら Windows の既定、それ以外はデバイスの名前
    virtual void select (const juce::String&) = 0;
    virtual int listVersion() const = 0;               // デバイスの一覧が変わると増える
    virtual juce::String status() const = 0;           // 今の様子（流している先、または流せない理由）
};
