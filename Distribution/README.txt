VcabOne 1.2.0
=============

声の処理を 1 つにまとめたプラグインです。
デノイズ → ボイスチェンジャー → EQ・ディエッサー → ゲート・コンプ・リミッター
の順に、1 つでかけます（VcabDenoise・VcabShift・VcabTone・VcabLevel と同じ処理）。
遅延は初期値で 36ms です。ボイチェンの段で「遅延 0ms」を選ぶと 1ms、
さらにリミッターの先読みをオフにすると 0ms になります
（ホストに報告する遅延。声の出だしの約 20ms は元の声の高さが残り、
音は初期値で約 2〜4ms 遅れます。オーディオ機器の遅延は別です）。
対応: Windows（64bit）

■ 中身
  VcabOne.exe   単体で動く EXE 版
  VcabOne.vst3  VST3 プラグイン

■ 使い方
  EXE 版: VcabOne.exe を実行し、「オーディオ設定」ボタンで
          入力と出力のデバイスを選びます。
          「モニタ」で、出力の音を別の出力デバイス（ヘッドフォンなど）にも流せます。
  VST3 版: VcabOne.vst3 をフォルダごと
          C:\Program Files\Common Files\VST3 にコピーし、DAW で読み込みます。

■ 画面
  タブで段（デノイズ・ボイチェン・トーン・レベル）を切り替えます。
  段の名前の右のチェックで、その段をオン/オフします。
  「録音の保存」で、直近 30 秒の入力と出力を WAV に保存できます。
  詳しい説明は、つまみや項目にマウスを乗せると出ます。

■ 注意
  ・ヘッドフォンで使ってください。スピーカーだとハウリング（大きな音）が
    起きることがあります。EXE 版は起動してすぐ音が出ます。
  ・署名をしていないため、初回に「PC が保護されました」と出たら
    「詳細情報」→「実行」を押してください。
  ・EXE 版の設定は %APPDATA%\VcabOne に保存されます。
  ・単体 4 つの保存した設定は読み込めません。

■ ライセンス
  Copyright (C) 2026 x120
  AGPLv3（LICENSE.txt）。使っているライブラリのライセンスは
  THIRD_PARTY_LICENSES.md にあります（GPLv3 の本文は GPL-3.0.txt）。
  この版のソースコード:
    https://github.com/xelloss120/VcabOne/releases/tag/v1.2.0
  VST is a trademark of Steinberg Media Technologies GmbH.
