#include "EditorStyle.h"

#if JUCE_WINDOWS
// windows.h を読まずに、使う 2 つだけを宣言する（JUCE の名前とぶつからないように）
extern "C" __declspec (dllimport) void* __stdcall GetAncestor (void* hwnd, unsigned int flags);
extern "C" __declspec (dllimport) int __stdcall IsIconic (void* hwnd);
#endif

namespace editor
{

bool minimised (const juce::Component& c)
{
    auto* peer = c.getPeer();
    if (peer == nullptr)
        return false; // 撮影ツールは、ウィンドウを出さずに描く
    if (peer->isMinimised())
        return true; // EXE
   #if JUCE_WINDOWS
    // VST3: 画面はホストのウィンドウの中の子ウィンドウで、子ウィンドウは最小化にならない。一番外のウィンドウを見る
    constexpr unsigned int kRoot = 2; // GA_ROOT
    if (auto* hwnd = peer->getNativeHandle())
        if (auto* root = GetAncestor (hwnd, kRoot))
            return IsIconic (root) != 0;
   #endif
    return false;
}

} // namespace editor
