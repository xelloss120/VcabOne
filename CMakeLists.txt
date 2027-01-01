cmake_minimum_required(VERSION 3.22)

project(VcabOne VERSION 1.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Visual C++ のランタイムを EXE と VST3 の中に組み込む（利用者の PC に Visual C++ 再頒布可能パッケージがなくても動くように）
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# ソースは UTF-8（日本語の文字列を含むため）
if(MSVC)
    add_compile_options(/utf-8)
endif()

# サブモジュールを取得していないときは、分かりやすいメッセージで止める（単体の中のサブモジュールは使わない。4.1）
foreach(sub external/JUCE external/rnnoise external/pffft singles/denoise singles/shift singles/eq singles/level)
    if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${sub}/.git)
        message(FATAL_ERROR "${sub} がありません。git submodule update --init ${sub} で取得してください（--recursive は付けない）")
    endif()
endforeach()

add_subdirectory(external/JUCE)

# ---- RNNoise（デノイズの声の判定。Xiph、BSD ライセンス。作りは VcabDenoise と同じ） ----
# 学習済みの重み（ソースの形で約 78MB）はリポジトリに含まれないので、公式の配布元から取得し、
# SHA-256 を照合してからビルドの作業フォルダに展開する（初回の設定のときだけ。インターネットが必要）
file(READ external/rnnoise/model_version RNNOISE_MODEL_HASH)
string(STRIP "${RNNOISE_MODEL_HASH}" RNNOISE_MODEL_HASH)
set(RNNOISE_MODEL_DIR ${CMAKE_BINARY_DIR}/rnnoise_model)
if(NOT EXISTS ${RNNOISE_MODEL_DIR}/src/rnnoise_data.c)
    message(STATUS "RNNoise の学習済みの重みを取得します")
    file(DOWNLOAD https://media.xiph.org/rnnoise/models/rnnoise_data-${RNNOISE_MODEL_HASH}.tar.gz
         ${RNNOISE_MODEL_DIR}/rnnoise_data.tar.gz
         EXPECTED_HASH SHA256=${RNNOISE_MODEL_HASH}
         TIMEOUT 300
         STATUS RNNOISE_DOWNLOAD_STATUS)
    list(GET RNNOISE_DOWNLOAD_STATUS 0 RNNOISE_DOWNLOAD_CODE)
    if(NOT RNNOISE_DOWNLOAD_CODE EQUAL 0)
        message(FATAL_ERROR "RNNoise の重みを取得できませんでした: ${RNNOISE_DOWNLOAD_STATUS}")
    endif()
    file(ARCHIVE_EXTRACT INPUT ${RNNOISE_MODEL_DIR}/rnnoise_data.tar.gz DESTINATION ${RNNOISE_MODEL_DIR}
         PATTERNS src/rnnoise_data.c src/rnnoise_data.h)
    file(REMOVE ${RNNOISE_MODEL_DIR}/rnnoise_data.tar.gz)
endif()
add_library(RNNoise STATIC
    external/rnnoise/src/denoise.c
    external/rnnoise/src/rnn.c
    external/rnnoise/src/pitch.c
    external/rnnoise/src/kiss_fft.c
    external/rnnoise/src/celt_lpc.c
    external/rnnoise/src/nnet.c
    external/rnnoise/src/nnet_default.c
    external/rnnoise/src/parse_lpcnet_weights.c
    external/rnnoise/src/rnnoise_tables.c
    external/rnnoise/src/x86/x86_dnn_map.c
    external/rnnoise/src/x86/x86cpu.c
    external/rnnoise/src/x86/nnet_sse4_1.c
    external/rnnoise/src/x86/nnet_avx2.c
    ${RNNOISE_MODEL_DIR}/src/rnnoise_data.c
)
target_include_directories(RNNoise PUBLIC external/rnnoise/include PRIVATE ${RNNOISE_MODEL_DIR}/src external/rnnoise/src)
target_compile_definitions(RNNoise PUBLIC RNNOISE_EXPORT=)
target_compile_definitions(RNNoise PRIVATE RNN_ENABLE_X86_RTCD OPUS_X86_MAY_HAVE_SSE OPUS_X86_MAY_HAVE_SSE2)
set_source_files_properties(external/rnnoise/src/x86/nnet_sse4_1.c PROPERTIES COMPILE_DEFINITIONS OPUS_X86_MAY_HAVE_SSE4_1)
if(MSVC)
    set_source_files_properties(external/rnnoise/src/x86/nnet_avx2.c PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
else()
    target_compile_definitions(RNNoise PRIVATE CPU_INFO_BY_C)
    set_source_files_properties(external/rnnoise/src/x86/nnet_sse4_1.c PROPERTIES COMPILE_OPTIONS "-msse4.1")
    set_source_files_properties(external/rnnoise/src/x86/nnet_avx2.c PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
endif()
set_target_properties(RNNoise PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(RNNoise PRIVATE /W0)
endif()

# ---- FFT（pffft。デノイズが使う。VcabDenoise と同じ） ----
add_library(PFFFT STATIC
    external/pffft/src/pffft.c
    external/pffft/src/pffft_common.c
)
target_include_directories(PFFFT PUBLIC external/pffft/include/pffft)
target_compile_definitions(PFFFT PRIVATE _USE_MATH_DEFINES PUBLIC PFFFT_STATIC_DEFINE)
set_target_properties(PFFFT PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(PFFFT PRIVATE /W0)
endif()

# ---- 単体 4 つの処理の部品（各 Source/Core。ファイルの並びと最適化の設定は、単体の CMakeLists.txt と同じにする） ----
# 単体の Source/Core は、どれも Engine.h・Params.h などの同じ名前のファイルを持つので、使う側には singles/ を渡し、
# <denoise/Source/Core/Engine.h> のように段の名前付きで読み込む
add_library(VcabDenoiseCore STATIC
    singles/denoise/Source/Core/Params.cpp
    singles/denoise/Source/Core/Engine.cpp
    singles/denoise/Source/Core/Dsp/FadingFir.cpp
    singles/denoise/Source/Core/Dsp/GainRule.cpp
    singles/denoise/Source/Core/Dsp/MinPhase.cpp
    singles/denoise/Source/Core/Dsp/NoiseEstimator.cpp
    singles/denoise/Source/Core/Dsp/TonalTracker.cpp
    singles/denoise/Source/Core/Dsp/VoiceDetector.cpp
)
target_include_directories(VcabDenoiseCore PRIVATE singles/denoise/Source/Core)
target_link_libraries(VcabDenoiseCore PRIVATE RNNoise PUBLIC PFFFT)

add_library(VcabShiftCore STATIC
    singles/shift/Source/Core/Params.cpp
    singles/shift/Source/Core/Engine.cpp
    singles/shift/Source/Core/EngineLowLatency.cpp
    singles/shift/Source/Core/Dsp/FollowEq.cpp
    singles/shift/Source/Core/Dsp/FormantTracker.cpp
    singles/shift/Source/Core/Dsp/Grain.cpp
    singles/shift/Source/Core/Dsp/PitchDetector.cpp
    singles/shift/Source/Core/Dsp/PitchRepair.cpp
    singles/shift/Source/Core/Dsp/WarpMap.cpp
)
target_include_directories(VcabShiftCore PRIVATE singles/shift/Source/Core)
if(MSVC)
    target_compile_options(VcabShiftCore PRIVATE /fp:fast) # VcabShift と同じ
endif()

add_library(VcabToneCore STATIC
    singles/eq/Source/Core/Params.cpp
    singles/eq/Source/Core/Engine.cpp
    singles/eq/Source/Core/Dsp/Biquad.cpp
    singles/eq/Source/Core/Dsp/DeEsser.cpp
    singles/eq/Source/Core/Dsp/Eq.cpp
)
target_include_directories(VcabToneCore PRIVATE singles/eq/Source/Core)

add_library(VcabLevelCore STATIC
    singles/level/Source/Core/Params.cpp
    singles/level/Source/Core/Engine.cpp
    singles/level/Source/Core/Dsp/Gate.cpp
    singles/level/Source/Core/Dsp/Compressor.cpp
    singles/level/Source/Core/Dsp/Limiter.cpp
    singles/level/Source/Core/Dsp/Reverb.cpp
)
target_include_directories(VcabLevelCore PRIVATE singles/level/Source/Core)

foreach(core VcabDenoiseCore VcabShiftCore VcabToneCore VcabLevelCore)
    set_target_properties(${core} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(MSVC)
        target_compile_options(${core} PRIVATE /W4)
    endif()
endforeach()

# ---- One の処理（4 段をつなぐ。JUCE に依存しない） ----
add_library(VcabOneCore STATIC
    Source/Core/OneParams.cpp
    Source/Core/Chain.cpp
)
target_include_directories(VcabOneCore PUBLIC singles Source/Core)
target_link_libraries(VcabOneCore PUBLIC VcabDenoiseCore VcabShiftCore VcabToneCore VcabLevelCore)
set_target_properties(VcabOneCore PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(VcabOneCore PRIVATE /W4)
endif()

# 使わない形式（音声の FLAC・Ogg Vorbis・Opus、画像の WebP）を JUCE から組み込まない（WAV と PNG だけ使う）
set(VCABONE_UNUSED_FORMATS JUCE_USE_FLAC=0 JUCE_USE_OGGVORBIS=0 JUCE_USE_OPUS=0 JUCE_USE_WEBP=0)

# ---- 開発用の WAV 処理ツール（11 章） ----
juce_add_console_app(vcabone_render PRODUCT_NAME "vcabone_render")

target_sources(vcabone_render PRIVATE Tools/Render/Main.cpp)

target_compile_definitions(vcabone_render PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    ${VCABONE_UNUSED_FORMATS}
)

target_link_libraries(vcabone_render
    PRIVATE
        VcabOneCore
        juce::juce_audio_formats
        juce::juce_events
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# ---- プラグイン（VST3 と EXE） ----
juce_add_plugin(VcabOne
    COMPANY_NAME "Vcab"
    PRODUCT_NAME "VcabOne"
    PLUGIN_MANUFACTURER_CODE Vcha
    PLUGIN_CODE Vcon
    FORMATS VST3 Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx
    ICON_BIG Resources/Icon.png
    ICON_SMALL Resources/IconSmall.png
)

target_sources(VcabOne PRIVATE
    Source/Plugin/PluginProcessor.cpp
    Source/Plugin/PluginEditor.cpp
    Source/Plugin/StagePage.cpp
    Source/Plugin/DenoisePage.cpp
    Source/Plugin/ShiftPage.cpp
    Source/Plugin/TonePage.cpp
    Source/Plugin/LevelPage.cpp
    Source/Plugin/MonitorView.cpp
    Source/Plugin/SpectrumView.cpp
    Source/Plugin/GraphView.cpp
    Source/Plugin/DisplayView.cpp
    Source/Plugin/LookAndFeel.cpp
    Source/Plugin/EditorStyle.cpp
    Source/Plugin/Recorder.cpp
)
# EXE 版の外枠（JUCE の外枠を写して日本語にしたもの。単体と同じ）
target_sources(VcabOne_Standalone PRIVATE Source/Standalone/VCStandaloneApp.cpp Source/Standalone/MonitorOutput.cpp)

target_compile_definitions(VcabOne PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_ASIO=1
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    ${VCABONE_UNUSED_FORMATS}
)

target_link_libraries(VcabOne
    PRIVATE
        VcabOneCore
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# ---- 開発用の画面の撮影ツール ----
juce_add_console_app(vcabone_shot PRODUCT_NAME "vcabone_shot")
target_sources(vcabone_shot PRIVATE
    Tools/Shot/Main.cpp
    Source/Plugin/PluginProcessor.cpp
    Source/Plugin/PluginEditor.cpp
    Source/Plugin/StagePage.cpp
    Source/Plugin/DenoisePage.cpp
    Source/Plugin/ShiftPage.cpp
    Source/Plugin/TonePage.cpp
    Source/Plugin/LevelPage.cpp
    Source/Plugin/MonitorView.cpp
    Source/Plugin/SpectrumView.cpp
    Source/Plugin/GraphView.cpp
    Source/Plugin/DisplayView.cpp
    Source/Plugin/LookAndFeel.cpp
    Source/Plugin/EditorStyle.cpp
    Source/Plugin/Recorder.cpp
)
target_include_directories(vcabone_shot PRIVATE Source/Plugin)
target_compile_definitions(vcabone_shot PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1  # 画面のタイマーを回すため（runDispatchLoopUntil）
    JucePlugin_Name="VcabOne"
    ${VCABONE_UNUSED_FORMATS}
)
target_link_libraries(vcabone_shot PRIVATE
    VcabOneCore
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

# ---- 開発用のモニターの試験ツール（DriftResampler に 2 つの時計を模して音を流す） ----
juce_add_console_app(vcabone_monitortest PRODUCT_NAME "vcabone_monitortest")
target_sources(vcabone_monitortest PRIVATE Tools/MonitorTest/Main.cpp)
target_compile_definitions(vcabone_monitortest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(vcabone_monitortest PRIVATE
    juce::juce_audio_formats
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)
