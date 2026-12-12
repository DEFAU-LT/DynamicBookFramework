// Built without the precompiled header (see CMakeLists.txt): only <Windows.h>, no game headers.
#include "engine/KeyboardLayout.h"

#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#    define NOMINMAX
#endif
#include <Windows.h>

namespace engine::KeyboardLayout
{
    char32_t ShortcutChar(std::uint32_t a_scanCode)
    {
        if (a_scanCode == 0 || a_scanCode >= 0x80) {
            return 0;  // extended keys (arrows, numpad enter...) are never letters
        }
        // the layout of the game window's thread (the player can switch layouts while playing)
        DWORD thread = 0;
        if (HWND window = ::GetForegroundWindow()) {
            thread = ::GetWindowThreadProcessId(window, nullptr);
        }
        const HKL  layout = ::GetKeyboardLayout(thread);
        const UINT vk = ::MapVirtualKeyExW(a_scanCode, MAPVK_VSC_TO_VK, layout);
        // letter and digit keys have the virtual-key code of the character they produce on this layout
        if (vk >= 'A' && vk <= 'Z') {
            return static_cast<char32_t>(vk - 'A' + 'a');
        }
        if (vk >= '0' && vk <= '9') {
            return static_cast<char32_t>(vk);
        }
        return 0;
    }
}
