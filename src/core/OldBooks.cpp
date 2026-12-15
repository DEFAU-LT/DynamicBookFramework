#include "core/OldBooks.h"

#include <algorithm>
#include <cctype>
#include <map>

namespace core::OldBooks
{
    namespace
    {
        std::string_view Trim(std::string_view a_s)
        {
            while (!a_s.empty() && std::isspace(static_cast<unsigned char>(a_s.front()))) {
                a_s.remove_prefix(1);
            }
            while (!a_s.empty() && std::isspace(static_cast<unsigned char>(a_s.back()))) {
                a_s.remove_suffix(1);
            }
            return a_s;
        }

        bool SameNoCase(std::string_view a, std::string_view b)
        {
            return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
            });
        }

        // the lines of a text ('\n', '\r\n' or '\r' line ends; without them)
        std::vector<std::string_view> Lines(std::string_view a_text)
        {
            std::vector<std::string_view> lines;
            std::size_t                   start = 0;
            for (std::size_t i = 0; i < a_text.size(); ++i) {
                if (a_text[i] == '\n' || a_text[i] == '\r') {
                    lines.push_back(a_text.substr(start, i - start));
                    if (a_text[i] == '\r' && i + 1 < a_text.size() && a_text[i + 1] == '\n') {
                        ++i;
                    }
                    start = i + 1;
                }
            }
            if (start < a_text.size()) {
                lines.push_back(a_text.substr(start));
            }
            return lines;
        }

        // KEY="value" in a line (1.x wrote them so)
        std::string Value(std::string_view a_line, std::string_view a_key)
        {
            const std::string pattern = std::string(a_key) + "=\"";
            std::size_t       at = a_line.find(pattern);
            // a whole key: ID must not match PARENT's ..._ID
            while (at != std::string_view::npos && at > 0 && std::isalnum(static_cast<unsigned char>(a_line[at - 1]))) {
                at = a_line.find(pattern, at + 1);
            }
            if (at == std::string_view::npos) {
                return {};
            }
            const auto start = at + pattern.size();
            const auto end = a_line.find('"', start);
            return end == std::string_view::npos ? std::string() : std::string(a_line.substr(start, end - start));
        }

        std::string StripEss(std::string a_id)
        {
            if (a_id.size() > 4 && SameNoCase(std::string_view(a_id).substr(a_id.size() - 4), ".ess")) {
                a_id.resize(a_id.size() - 4);
            }
            return a_id;
        }

        // the save ids 1.x wrote are clean; the first save of a character has garbage as parent
        bool LooksLikeId(std::string_view a_id)
        {
            return !a_id.empty() && std::ranges::all_of(a_id, [](char c) { return static_cast<unsigned char>(c) >= 0x20 && static_cast<unsigned char>(c) < 0x7F; });
        }
    }

    std::vector<Mapping> ParseMappings(std::string_view a_ini)
    {
        std::vector<Mapping> out;
        bool                 inBooks = false;
        for (auto line : Lines(a_ini)) {
            line = Trim(line);
            if (line.empty() || line.front() == ';' || line.front() == '#') {
                continue;
            }
            if (line.front() == '[') {
                const auto close = line.find(']');
                inBooks = close != std::string_view::npos && SameNoCase(Trim(line.substr(1, close - 1)), "Books");
                continue;
            }
            const auto eq = line.find('=');
            if (!inBooks || eq == std::string_view::npos) {
                continue;
            }
            const auto title = Trim(line.substr(0, eq));
            auto       file = Trim(line.substr(eq + 1));
            if (file.size() >= 2 && file.front() == '"' && file.back() == '"') {
                file = file.substr(1, file.size() - 2);
            }
            if (!title.empty() && !file.empty()) {
                out.push_back({ std::string(title), std::string(file) });
            }
        }
        return out;
    }

    std::vector<Save> ParseHistory(std::string_view a_log)
    {
        std::vector<Save> out;
        for (const auto line : Lines(a_log)) {
            auto id = StripEss(Value(line, "ID"));
            if (id.empty()) {
                continue;
            }
            auto parent = StripEss(Value(line, "PARENT"));
            if (!LooksLikeId(parent)) {
                parent.clear();
            }
            out.push_back({ std::move(id), std::move(parent), Value(line, "TIMELINE") });
        }
        return out;
    }

    std::string CharacterOf(std::string_view a_saveId)
    {
        const auto first = a_saveId.find('_');
        if (first == std::string_view::npos) {
            return {};
        }
        const auto second = a_saveId.find('_', first + 1);
        return second == std::string_view::npos ? std::string() : std::string(a_saveId.substr(first + 1, second - first - 1));
    }

    std::set<std::string> Chain(const std::vector<Save>& a_history, std::string_view a_save)
    {
        std::map<std::string, std::string, std::less<>> parents;
        for (const auto& save : a_history) {
            parents[save.id] = save.parent;  // later lines win (a save overwritten)
        }
        std::set<std::string> chain;
        std::string           at = StripEss(std::string(a_save));
        while (!at.empty() && chain.insert(at).second) {
            const auto it = parents.find(at);
            if (it == parents.end()) {
                break;
            }
            at = it->second;
        }
        return chain;
    }

    std::string Assemble(std::string_view a_file, const std::set<std::string>& a_chain)
    {
        std::string out;
        bool        inBlock = false;
        bool        keep = false;
        for (const auto line : Lines(a_file)) {
            if (line.starts_with(";;SAVE_BLOCK ")) {
                inBlock = true;
                keep = a_chain.contains(StripEss(Value(line, "ID")));
                continue;
            }
            if (line.starts_with(";;END_SAVE_DATA;;")) {
                inBlock = false;
                continue;
            }
            if (!inBlock || keep) {
                out.append(line);
                out.push_back('\n');
            }
        }
        return out;
    }

    Marks TakeBookmarks(std::string_view a_text)
    {
        Marks out;
        for (const auto line : Lines(a_text)) {
            const auto trimmed = Trim(line);
            if (trimmed.size() > 10 && trimmed.starts_with("[bookmark") && trimmed.back() == ']') {
                const auto digits = trimmed.substr(9, trimmed.size() - 10);
                if (!digits.empty() && std::ranges::all_of(digits, [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; })) {
                    out.marks.emplace_back(out.text.size(), static_cast<unsigned>(std::stoul(std::string(digits))));
                    continue;
                }
            }
            out.text.append(line);
            out.text.push_back('\n');
        }
        return out;
    }
}
