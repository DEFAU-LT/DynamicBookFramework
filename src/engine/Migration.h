#pragma once

// Migration of Dynamic Book Framework 1.x books (core/OldBooks has the format). 1.x kept the text in
// files next to the plugin, per book title, with each save's entries in blocks; 2.0 keeps it in the
// save. The settings menu lists the 1.x saves found in its history (newest first, this character's
// first) and imports, for the one chosen, every mapped book: the text that save showed, its
// "[bookmarkN]" lines as bookmarks. docs/Design.md 10m.
namespace engine::Migration
{
    struct OldSave
    {
        std::string id;         // the 1.x save id (the save file name)
        std::string character;  // its character code
        bool        thisCharacter;
    };

    struct Scan
    {
        bool                 found = false;  // the 1.x folder exists
        std::size_t          books = 0;      // mapped books with a text file
        std::vector<OldSave> saves;          // newest first; this character's first
    };

    void OnLoadingSave(std::string_view a_saveName);  // SKSE kPreLoadGame / kSaveGame: the save's file name
    [[nodiscard]] Scan Look();                        // reads the 1.x files (any thread)

    struct Result
    {
        std::size_t              imported = 0;
        std::size_t              bookmarks = 0;
        std::vector<std::string> skipped;  // "title: why"
    };
    // Main thread. a_replace: also books already written in with 2.0.
    Result Import(std::string_view a_saveId, bool a_replace);
}
