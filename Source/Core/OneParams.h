// One のパラメータ（5 章）。表は One で書き直さず、単体 4 つの表を読んで作る。
// 保存とホストのキーには段の頭（dn_・sh_・tn_・lv_）を付ける。
// 1 つにまとめるもの: 入力チャンネル（4 → 1）、バイパス（4 → 全体の 1 つ ＋ 段のオン/オフ 4 つ）。
// JUCE には依存しない（WAV の処理ツールでも使う）。
#pragma once

#include <denoise/Source/Core/Params.h>
#include <eq/Source/Core/Params.h>
#include <level/Source/Core/Params.h>
#include <shift/Source/Core/Params.h>

#include <array>
#include <string>
#include <vector>

namespace vcab::one
{

// 段（処理の順）
enum class Stage : int { denoise, shift, tone, level };
constexpr int kNumStages = 4;

const char* stagePrefix (Stage s); // "dn_" など
const char* stageName (Stage s);   // 「デノイズ」など（UTF-8）

// One が自分で持つパラメータのキー
namespace keys
{
constexpr const char* bypass = "bypass";
constexpr const char* inputChannel = "input_channel";
const char* stageOn (Stage s); // "dn_on" など
// ゲートの先読み（8 章 a）: ゲートの判定を、ボイチェンの前（デノイズの後）の音で、アタックの分だけ先に行う。
// プラグインでは常にオンで、つまみはない。このキーは処理ツール（vcabone_render）だけのもの。回帰テストで、
// 先読みのない単体のレベルと比べるときに 0 にする
constexpr const char* gateLookahead = "lv_gate_lookahead";
} // namespace keys

// 単体の表のうち、One で 1 つにまとめたので段の中には出さないもの（各段のバイパスと入力チャンネル）
bool isMerged (Stage s, int index);

// 実行中の値の一式（音の処理のスレッドが塊ごとに受け取る）
struct Values
{
    denoise::ParamValues dn;                         // bypass は stageOn の裏返し、inputChannel は使わない
    std::array<float, shift::kNumParams> sh {};    // inputChannel は使わない
    std::array<float, tone::kNumParams> tn {};    // bypass は stageOn の裏返し
    std::array<float, level::kNumParams> lv {};    // bypass は stageOn の裏返し
    std::array<bool, kNumStages> on { true, true, true, true };
    bool bypass = false;
    int inputChannel = 0;                       // 0 = 自動、1 = 1ch、2 = 2ch、3 = 平均
    bool gateLookahead = true;                  // ゲートの先読み（8 章 a。プラグインでは常にオン）

    Values(); // 単体 4 つの初期値で埋める

    // 段のオン/オフを、各段のバイパスに写す（値を変えたら呼ぶ）
    void syncBypass();
};

// キーで値を変える（処理ツール用）。知らないキーか、範囲の外なら false と理由
bool setByKey (Values& v, const std::string& key, float value, std::string& error);

// キーの一覧（処理ツールの --list 用）。{ キー, 名前, 範囲と初期値の説明 }
struct KeyInfo
{
    std::string key, name, detail;
};
std::vector<KeyInfo> listKeys();

} // namespace vcab::one
