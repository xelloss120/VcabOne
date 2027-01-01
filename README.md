# VcabOne

![VcabOne の画面（EXE 版。声を流しているときのレベルの段。タブでデノイズ・ボイチェン・トーン・レベルの画面を切り替える）](docs/screenshot.png)

声の処理を 1 つにまとめたプラグインです。デノイズ → ボイスチェンジャー → EQ・ディエッサー → ゲート・コンプ・リミッターを、この順に 1 つでかけます。

中身は、単体で公開している次の 4 つと同じ処理です（同じコードを参照していて、同じ設定なら、4 つを順につないだときとビットまで同じ音になります）。

| 段 | 単体 | 中身 |
|---|---|---|
| デノイズ | [VcabDenoise](https://github.com/xelloss120/VcabDenoise) | ファンのような定常的なノイズと、狭帯域の持続音を下げる |
| ボイチェン | [VcabShift](https://github.com/xelloss120/VcabShift) | 声の高さとフォルマント（声の響き）を変える |
| トーン | [VcabTone](https://github.com/xelloss120/VcabTone) | EQ とディエッサー |
| レベル | [VcabLevel](https://github.com/xelloss120/VcabLevel) | ゲート・コンプ・ゲイン・リバーブ・リミッター |

| 項目 | 内容 |
|---|---|
| 形式 | VST3 プラグインと、単体で動く EXE 版 |
| 対応 | Windows（64bit） |
| 遅延 | 初期値で 36ms。ボイチェンを「遅延 0ms」にすると 1ms |
| 負荷 | CPU 1 コアの約 7.5%（48kHz） |

- 遅延は、ボイチェンの 35ms とレベルの 1ms（リミッターの先読み）です。ボイチェンの探索下限・遅延モードと、リミッターの「先読み」で変わり、段のオン/オフでは変わりません。
- ボイチェンを「遅延 0ms」にし、リミッターの「先読み」もオフにすると、ホストに報告する遅延は 0ms になります。先読みをしないので、声の出だしの約 20ms は元の声の高さが残り、ゲートの先読みも効きません。0ms でも、フォルマントを動かす処理により、音は初期値で約 2〜4ms 遅れます。オーディオ機器の遅延は別にかかります。
- 負荷は、初期値での音の処理だけの値です。

## 1 つにまとめて変わること

- **つなぐ手間と、設定の保存が 1 つで済みます。** ホストに 4 つ並べる必要がなく、設定も 1 つにまとめて保存します。
- **EXE 版だけで、ホストなしに声の処理を全部できます。** オーディオインターフェースの ASIO にも直接つなげます。
- **入力チャンネル、バイパス、設定値初期化は 1 か所です。** 段ごとのオン/オフと、段ごとの設定値初期化もあります。
- **ゲートが語頭を切りません。** ゲートの開け閉めの判定を、ボイチェンの前（デノイズの後）の音で行います。ボイチェンの遅延の分だけ先の音が見えるので、遅延を増やさずに、話し始めより少し早く開け始めます。ボイチェンやトーンの設定で音量が変わっても、ゲートの効き方は変わりません。（早く開け始めるのは、ボイチェンが「遅延 標準」のときだけです）
- **試聴は、その段の音をそのまま聞けます。** デノイズの「抑制ノイズ試聴」と、トーンの「削った音だけを聞く」は、後ろの段を通さずに出します（単体で聞くときと同じ音）。同時にはどちらか 1 つです。
- **録音の保存**: 上の「録音の保存」ボタンで、直近 30 秒の入力（処理の前）と出力を WAV に保存します。気になる音があったときに、後から聞き比べられます。
- **モニター（EXE 版だけ）**: 出力の音を、選んだ出力デバイスにも流します（Windows の「このデバイスを聴く」と同じこと）。たとえば、出力は仮想オーディオケーブルへ、モニターはヘッドフォンへ、のように使えます。

## 画面

上の段に、入力チャンネル、オーディオ設定とモニター（EXE 版だけ）、録音の保存、設定値初期化。その下のタブで段を切り替え、各段のつまみとグラフを出します。つまみは単体と同じで、マウスを乗せると説明が出ます。タブの名前の右のチェックで、その段をオン/オフします（オフの段は素通し）。右端に全体の遅延と、全体のバイパスがあります。

## 使うときの注意

**ヘッドフォンで使ってください。** スピーカーで鳴らすと、出た音をマイクが拾って、ハウリング（キーンという大きな音）が起きることがあります。EXE 版は、起動してすぐ音が出るように、入力の消音を初めからオフにしています。

EXE 版の初回は、「オーディオ設定」ボタンから、入力と出力のデバイスを選んでください。マイクの入力チャンネル（1ch / 2ch）は、初期値の「自動」で、音が来ているほうを選びます。

単体 4 つの保存した設定は読み込めません。One で設定し直してください。

## EXE 版を初めて起動するとき

署名をしていないので、ダウンロードした EXE を初めて実行すると、Windows の「PC が保護されました」という青い画面が出ます。次のどちらかで実行できます。

- 「詳細情報」を押してから「実行」を押す
- 実行する前に、EXE（または ZIP）を右クリック → プロパティ → 下のほうの「許可する」にチェック → OK

一度実行すれば、同じファイルでは次から出ません。

## ビルド

必要なもの: Visual Studio 2022（C++ によるデスクトップ開発）、CMake 3.22 以上、Git

```
git clone https://github.com/xelloss120/VcabOne.git
cd VcabOne
git submodule update --init
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

- `C:\src` のような浅い場所に置いてください。深い場所だと、Windows のパスの長さの制限で、clone やサブモジュールの取得が失敗することがあります。
- サブモジュールは、単体 4 つ（`singles/`。音の処理の `Source/Core` だけを使う）と、JUCE・RNNoise・pffft（`external/`）です。`--recursive` は要りません（単体の中のサブモジュールは使いません）。
- CMake は、Visual Studio に同梱のものも使えます（「Developer PowerShell for VS 2022」から実行すると、`cmake` コマンドが使えます）。

初回の `cmake -S ...` のときに、RNNoise の学習済みの重み（約 58MB）を公式の配布元（media.xiph.org）から取得します。インターネットにつながった状態で実行してください。

できるもの:

| ファイル | 内容 |
|---|---|
| `build/VcabOne_artefacts/Release/VST3/VcabOne.vst3` | VST3 プラグイン（フォルダ。フォルダごとコピーして使う） |
| `build/VcabOne_artefacts/Release/Standalone/VcabOne.exe` | EXE 版 |
| `build/vcabone_render_artefacts/Release/vcabone_render.exe` | 開発用の WAV 処理ツール |
| `build/vcabone_shot_artefacts/Release/vcabone_shot.exe` | 開発用の画面の撮影ツール（WAV を流しながら、4 つの段の画面を PNG に書き出す。この README の画像もこれで作った） |
| `build/vcabone_monitortest_artefacts/Release/vcabone_monitortest.exe` | 開発用のモニターの試験ツール（2 つのデバイスの時計のずれを模して、つなぎ方を確かめる） |

## 開発用のツール

`vcabone_render` は、WAV ファイルにプラグインと同じ処理をかけて書き出します。キーは単体のキーに段の頭（`dn_`・`sh_`・`tn_`・`lv_`）を付けたものです（`--list` で一覧）。

```
vcabone_render --in voice.wav --out out.wav
vcabone_render --in voice.wav --out out.wav --set sh_pitch=7 --set lv_on=0
vcabone_render --in voice.wav --out out.wav --set-at 5 dn_on=0
vcabone_render --list
```

`Tools/Regress/singles_chain.py` は、One の出力と、単体 4 つの処理ツールを順に通した出力を、ビットまで比べる回帰テストです（Python 3、numpy、soundfile が要ります。使い方はファイルの頭）。

`Tools/Icon/make_icon.py` は、アイコンを作ります。

## ライセンス

Copyright (C) 2026 x120

[AGPLv3](LICENSE)（AGPL-3.0-only）。使っているライブラリ（JUCE、RNNoise、pffft など）のライセンスは [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) にまとめています。ASIO SDK を GPLv3 で使っているため、GPLv3 の本文を [LICENSES/GPL-3.0.txt](LICENSES/GPL-3.0.txt) に置いています。

アイコンの図柄は VoiChanAlgoBox のアイコン（同じ作者）を使っています。文字は Noto Sans Bold（SIL Open Font License）です。

VST is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries.
