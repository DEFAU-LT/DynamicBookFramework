#pragma once

#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Dynamic Book Framework 1.x books, read for migration (engine/Migration). 1.x kept, in
// Data/SKSE/Plugins/DynamicBookFramework/:
//  - any .ini (also in subfolders): [Books] <book title> = <file>.txt, the text in books/<file>.txt;
//  - the text: lines of plain text / HTML, "[bookmarkN]" lines for bookmarks, and per-save entries
//    in blocks ";;SAVE_BLOCK ID="<save>" TIMELINE=".." PARENT="<save>";;" .. ";;END_SAVE_DATA;;";
//  - _SaveHistory.log: one line per save, ID="<save>" TIMELINE=".." PARENT="<save it was loaded from>".
// A book showed its text outside blocks plus the blocks of the loaded save and its ancestors.
// Save ids are the save file names without ".ess": Save4_DDC6E878_0_..., the second part the character.
namespace core::OldBooks
{
    struct Mapping
    {
        std::string title;  // the book's name in game
        std::string file;   // under books/
    };
    // The [Books] section of one ini (keys case as written; section name any case).
    std::vector<Mapping> ParseMappings(std::string_view a_ini);

    struct Save
    {
        std::string id;
        std::string parent;
        std::string timeline;
    };
    std::vector<Save> ParseHistory(std::string_view a_log);

    // "Save4_DDC6E878_0_..." -> "DDC6E878" (empty if not that shape)
    std::string CharacterOf(std::string_view a_saveId);

    // a_save and its ancestors through the history (stops at unknown ids and loops)
    std::set<std::string> Chain(const std::vector<Save>& a_history, std::string_view a_save);

    // The text a book showed for that chain: static text + the chain's blocks, in file order.
    std::string Assemble(std::string_view a_file, const std::set<std::string>& a_chain);

    // Lines "[bookmarkN]" taken out: the text without them, and where each one was (byte offsets in
    // the returned text: the start of the line that followed it) with its N.
    struct Marks
    {
        std::string                                   text;
        std::vector<std::pair<std::size_t, unsigned>> marks;
    };
    Marks TakeBookmarks(std::string_view a_text);
}
