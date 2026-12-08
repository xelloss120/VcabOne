// 画面の色と大きさ（6 章。単体 4 つの EditorStyle.h をまとめたもの。値は単体と同じ）
#pragma once

#include "LookAndFeel.h"

namespace editor
{

inline juce::String utf8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

// 画面のウィンドウが最小化されているか。最小化している間は、段の画面とグラフのタイマーを止め、負荷を減らす。
// VST3 の画面はホストのウィンドウの中の子ウィンドウなので、一番外のウィンドウ（ホスト）が最小化されているかも見る。
// （isShowing で見ないのは、撮影ツールがウィンドウを出さずに描くため。isShowing は子ウィンドウの最小化に気づかないため）
bool minimised (const juce::Component& c);

// 地の色
inline const juce::Colour kBackground { 0xff17202e };
inline const juce::Colour kPanel { 0xff1e2a3c };
inline const juce::Colour kBox { 0xff273550 };   // デノイズの詳細の枠の中の箱
inline const juce::Colour kText { 0xffe2e8f2 };
inline const juce::Colour kGraph { 0xff0f1724 }; // スペクトルとメーターの下地
inline const juce::Colour kGrid { 0x22ffffff };
inline const juce::Colour kDim { 0xff7a8494 };
inline const juce::Colour kFrame { 0xff4a90e0 }; // 流れの帯の、選んだ段の枠（アイコンの帯も同じ色）

// 線と印の色（共通）
inline const juce::Colour kInputColour { 0xff4fa3e0 };  // 入力: 青
inline const juce::Colour kOutputColour { 0xfff0a040 }; // 出力: 橙

// デノイズ
inline const juce::Colour kNoiseColour { 0xff60d080 };  // ノイズ推定: 緑
inline const juce::Colour kGainColour { 0xffe87a8a };   // 抑制量（メーターとモニターの塗り）: 薄い赤
inline const juce::Colour kPausedColour { 0xff7a8494 }; // 推定を止めている間: グレー
inline const juce::Colour kNotchColour { 0xffe0c040 };  // 狭帯域ノイズ: 黄
inline const juce::Colour kVoiceColour { 0xffc8a0f0 };  // 声あり判定: 薄紫

// ボイチェン
inline const juce::Colour kWarpColour { 0xffe870a8 };   // フォルマントの動く量: 桃
inline const juce::Colour kUnvoicedColour { 0xff39414f }; // 有声・無声の履歴の、無声の部分: 暗い灰色
inline const juce::Colour kUnvoicedWarpColour { 0xff5cc8a0 }; // 無声音のフォルマントの動く量: 緑

// トーン
inline const juce::Colour kEqColour { 0xffe8c050 };     // EQ の特性: 黄
inline const juce::Colour kCutColour { 0xffe87a8a };    // ディエッサーの削り量: 薄い赤
inline const juce::Colour kSibilantColour { 0xffc8a0f0 }; // サ行の検出: 薄紫
inline const juce::Colour kLowerBandColour { 0xff5cc8a0 }; // ディエッサーの判定の下の帯域: 緑

// レベル
inline const juce::Colour kGateColour { 0xffc8a0f0 };    // ゲート: 薄紫
inline const juce::Colour kCompColour { 0xffe8c050 };    // コンプ: 黄
inline const juce::Colour kLimiterColour { 0xffe87a8a }; // リミッター: 薄い赤
inline const juce::Colour kCurveColour { 0xff5cc8a0 };   // 入出力の特性: 緑

inline constexpr float kFont = VCLookAndFeel::kMinFontSize; // 文字の大きさの下限（ツールチップと同じ）
inline constexpr int kMargin = 8;

} // namespace editor
