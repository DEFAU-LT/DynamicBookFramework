#pragma once

// Keyboard shortcuts as written in the ini: "Ctrl+B", "Ctrl+Shift+Z", "Ctrl+Alt+7".
// The key is the character the keyboard layout produces (so "Ctrl+Z" is the Z key on AZERTY too).
// Every shortcut needs Ctrl: without it the key would type a letter.

#include <optional>
#include <string>
#include <string_view>

namespace core
{
    struct Shortcut
    {
        bool     shift{ false };
        bool     alt{ false };
        char32_t key{ 0 };  // lower case letter or digit

        friend bool operator==(const Shortcut&, const Shortcut&) = default;
    };

    std::optional<Shortcut> ParseShortcut(std::string_view a_text);
    std::string             ToString(const Shortcut& a_shortcut);

    // The character a key press produced (with Ctrl held), normalised like Shortcut::key.
    // Handles control characters some systems send instead (Ctrl+Z = 0x1A).
    char32_t ShortcutKey(char32_t a_produced);
}
