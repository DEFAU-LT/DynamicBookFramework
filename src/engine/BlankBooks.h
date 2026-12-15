#pragma once

// Blank journals and notes crafted at a tanning rack (docs/Design.md 10f). The plugin
// (DynamicBookFramework.esp, tools/makeesp) holds two blank items and their recipes. Every copy of a
// plugin item shares one text, so the player must never get the blank itself: each recipe is
// pointed (at runtime) at a spare created book of its own, looking like the blank and named like
// it. Crafting hands that book over directly (one item arrives: one "added" notification, also with
// HUD mods that announce every new item), and the next spare is made at once. The spares are kept
// in the co-save. A blank that still reaches the player (an older save, the console) is swapped for
// a book of its own; so is a second copy of a spare, should the crafting menu hand the same one out
// twice.
//
// Crafted books keep the blank's name until renamed on the settings page.

namespace engine::BlankBooks
{
    inline constexpr RE::FormID kJournal = 0x801;  // local FormIDs in DynamicBookFramework.esp
    inline constexpr RE::FormID kNote = 0x802;
    inline constexpr RE::FormID kJournalRecipe = 0x803;
    inline constexpr RE::FormID kNoteRecipe = 0x804;

    // kDataLoaded: finds the blanks and their recipes, listens for items entering the player's inventory.
    void Install();

    // kPostLoadGame / kNewGame (main thread): a spare for each recipe (kept from the save, or new),
    // the recipes pointed at them.
    void PrepareSpares();

    // A created book made from a blank journal or note.
    [[nodiscard]] bool IsFromBlank(RE::FormID a_book);

    // Storage's co-save callbacks (record: the two spares).
    void Save(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type);
    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
    void Revert();
}
