#include "core/Shortcut.h"

#include <vector>

namespace core
{
    namespace
    {
        char Lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

        std::string Trim(std::string_view s)
        {
            std::size_t b = 0, e = s.size();
            while (b < e && (s[b] == ' ' || s[b] == '\t')) ++b;
            while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t')) --e;
            std::string out(s.substr(b, e - b));
            for (auto& c : out) c = Lower(c);
            return out;
        }
    }

    std::optional<Shortcut> ParseShortcut(std::string_view a_text)
    {
        Shortcut                 out;
        bool                     ctrl = false;
        std::vector<std::string> parts;
        std::size_t              start = 0;
        for (std::size_t i = 0; i <= a_text.size(); ++i) {
            if (i == a_text.size() || a_text[i] == '+') {
                parts.push_back(Trim(a_text.substr(start, i - start)));
                start = i + 1;
            }
        }
        if (parts.size() < 2) {
            return std::nullopt;
        }
        for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
            const auto& p = parts[i];
            if (p == "ctrl" || p == "control") {
                ctrl = true;
            } else if (p == "shift") {
                out.shift = true;
            } else if (p == "alt") {
                out.alt = true;
            } else {
                return std::nullopt;
            }
        }
        const auto& key = parts.back();
        if (!ctrl || key.size() != 1 || !((key[0] >= 'a' && key[0] <= 'z') || (key[0] >= '0' && key[0] <= '9'))) {
            return std::nullopt;
        }
        out.key = static_cast<char32_t>(key[0]);
        return out;
    }

    std::string ToString(const Shortcut& a_shortcut)
    {
        std::string out = "Ctrl+";
        if (a_shortcut.shift) out += "Shift+";
        if (a_shortcut.alt) out += "Alt+";
        const char k = static_cast<char>(a_shortcut.key);
        out.push_back((k >= 'a' && k <= 'z') ? static_cast<char>(k - 'a' + 'A') : k);
        return out;
    }

    char32_t ShortcutKey(char32_t a_produced)
    {
        if (a_produced >= 1 && a_produced <= 26) {
            return a_produced + U'a' - 1;  // control character
        }
        if (a_produced >= U'A' && a_produced <= U'Z') {
            return a_produced - U'A' + U'a';
        }
        return a_produced;
    }
}
