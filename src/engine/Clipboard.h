#pragma once

// Windows clipboard (plain text). Implemented in a file of its own that includes <Windows.h>
// without the plugin's precompiled header.

#include <optional>
#include <string>
#include <string_view>

namespace engine::Clipboard
{
    std::optional<std::u16string> GetText();
    bool                          SetText(std::u16string_view a_text);
}
