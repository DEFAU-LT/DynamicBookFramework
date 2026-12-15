#include "engine/Migration.h"

#include "core/Html.h"
#include "core/OldBooks.h"
#include "core/Utf.h"
#include "engine/Books.h"
#include "engine/Storage.h"

#include <filesystem>
#include <fstream>
#include <sstream>

namespace engine::Migration
{
    namespace
    {
        namespace fs = std::filesystem;

        const fs::path kFolder = "Data/SKSE/Plugins/DynamicBookFramework";  // 1.x's folder
        constexpr char16_t kMark = 0xE000;                                  // a bookmark's place while converting

        std::mutex  g_lock;
        std::string g_save;  // the save being played (its file name, no ".ess")

        std::string ReadFile(const fs::path& a_path)
        {
            std::ifstream in(a_path, std::ios::binary);
            std::ostringstream text;
            text << in.rdbuf();
            auto s = text.str();
            if (s.starts_with("\xEF\xBB\xBF")) {
                s.erase(0, 3);  // UTF-8 BOM
            }
            return s;
        }

        // [Books] of every ini in 1.x's folder (subfolders too), the text files that exist
        std::vector<core::OldBooks::Mapping> Mappings()
        {
            std::vector<core::OldBooks::Mapping> out;
            std::error_code                      ec;
            if (!fs::is_directory(kFolder, ec)) {
                return out;
            }
            for (fs::recursive_directory_iterator it(kFolder, ec), end; !ec && it != end; it.increment(ec)) {
                if (!it->is_regular_file(ec) || it->path().extension() != ".ini") {
                    continue;
                }
                for (auto& mapping : core::OldBooks::ParseMappings(ReadFile(it->path()))) {
                    if (fs::is_regular_file(kFolder / "books" / mapping.file, ec)) {
                        out.push_back(std::move(mapping));
                    }
                }
            }
            return out;
        }

        bool SameNoCase(std::string_view a, std::string_view b)
        {
            return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
            });
        }

        RE::TESObjectBOOK* BookTitled(std::string_view a_title)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) {
                return nullptr;
            }
            for (auto* book : data->GetFormArray<RE::TESObjectBOOK>()) {
                const char* name = book ? book->GetFullName() : nullptr;
                if (name && SameNoCase(name, a_title)) {
                    return book;
                }
            }
            return nullptr;
        }

        std::string WithoutEss(std::string_view a_name)
        {
            std::string name(a_name.substr(0, a_name.find('\0')));  // the message may count its terminator
            if (name.size() > 4 && SameNoCase(std::string_view(name).substr(name.size() - 4), ".ess")) {
                name.resize(name.size() - 4);
            }
            return name;
        }
    }

    void OnLoadingSave(std::string_view a_saveName)
    {
        std::scoped_lock lock(g_lock);
        g_save = WithoutEss(a_saveName);
    }

    Scan Look()
    {
        Scan            scan;
        std::error_code ec;
        scan.found = fs::is_directory(kFolder, ec);
        if (!scan.found) {
            return scan;
        }
        scan.books = Mappings().size();
        std::string current;
        {
            std::scoped_lock lock(g_lock);
            current = g_save;
        }
        const auto me = core::OldBooks::CharacterOf(current);
        auto       history = core::OldBooks::ParseHistory(ReadFile(kFolder / "_SaveHistory.log"));
        std::reverse(history.begin(), history.end());  // newest first (1.x appended)
        std::set<std::string> seen;
        for (const auto& save : history) {
            if (seen.insert(save.id).second) {
                const auto who = core::OldBooks::CharacterOf(save.id);
                scan.saves.push_back({ save.id, who, !me.empty() && who == me });
            }
        }
        std::stable_partition(scan.saves.begin(), scan.saves.end(), [](const OldSave& a_save) { return a_save.thisCharacter; });
        return scan;
    }

    Result Import(std::string_view a_saveId, bool a_replace)
    {
        Result     result;
        const auto history = core::OldBooks::ParseHistory(ReadFile(kFolder / "_SaveHistory.log"));
        const auto chain = core::OldBooks::Chain(history, a_saveId);
        for (const auto& mapping : Mappings()) {
            auto* book = BookTitled(mapping.title);
            if (!book) {
                result.skipped.push_back(mapping.title + ": no book with that name in this game");
                continue;
            }
            if (!a_replace && Storage::Find(book->GetFormID())) {
                result.skipped.push_back(mapping.title + ": already written in with this version");
                continue;
            }
            auto marks = core::OldBooks::TakeBookmarks(core::OldBooks::Assemble(ReadFile(kFolder / "books" / mapping.file), chain));
            // each bookmark's place marked in the text, found again after the conversion
            auto text = marks.text;
            for (auto it = marks.marks.rbegin(); it != marks.marks.rend(); ++it) {
                text.insert(std::min(it->first, text.size()), "\xEE\x80\x80");  // U+E000 in UTF-8
            }
            auto doc = core::ImportHtml(core::ToUtf16(text));
            core::Bookmarks bookmarks;
            std::size_t     n = 0;
            for (std::size_t at = doc.text.find(kMark); at != std::u16string::npos; at = doc.text.find(kMark, at)) {
                doc.Replace(at, at + 1, core::RichText{});
                const auto label = n < marks.marks.size() ? std::format("Bookmark {}", marks.marks[n].second) : std::string("Bookmark");
                core::Insert(bookmarks, { at, core::ToUtf16(label), 0 });
                ++n;
            }
            if (doc.Empty() && bookmarks.empty()) {
                result.skipped.push_back(mapping.title + ": nothing written for that save");
                continue;
            }
            Books::SetText(book->GetFormID(), std::move(doc));
            Storage::SetBookmarks(book->GetFormID(), std::move(bookmarks));
            result.bookmarks += n;
            ++result.imported;
            logger::info("Migration: '{}' ({}) imported from {} for save {}, {} bookmarks", mapping.title, mapping.file, kFolder.string(), a_saveId, n);
        }
        for (const auto& why : result.skipped) {
            logger::info("Migration: skipped {}", why);
        }
        return result;
    }
}
