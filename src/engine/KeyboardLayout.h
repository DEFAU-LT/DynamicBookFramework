#pragma once

// Which letter or digit a key is on the player's keyboard layout (AZERTY, QWERTZ, ...), from the key's
// DirectInput scan code. Used for Ctrl shortcuts: the character Windows produces for Ctrl+letter is a
// control character, and Skyrim drops some of them (Ctrl+M = carriage return never arrives).
// Built without the precompiled header (it includes <Windows.h>), like Clipboard.cpp.

#include <cstdint>

namespace engine::KeyboardLayout
{
    // 'a'..'z' or '0'..'9', 0 for any other key.
    char32_t ShortcutChar(std::uint32_t a_scanCode);
}
