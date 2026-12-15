#pragma once

// Edited books, stored per save game in the SKSE cosave (<save>.skse).
//   - only books the player changed are stored, keyed by the book's form
//     (all copies of a book share their text, like vanilla)
//   - load order changes are handled by SKSE (ResolveFormID); books whose plugin is gone are dropped
//   - new game / loading another save clears everything first (revert)
// Byte format: core/SaveFormat.h.

#include "core/Access.h"
#include "core/Bookmarks.h"
#include "core/RichText.h"

namespace engine::Storage
{
    void Register();

    std::optional<core::RichText> Find(RE::FormID a_book);
    void                          Set(RE::FormID a_book, core::RichText a_doc);
    void                          Erase(RE::FormID a_book);
    std::size_t                   Count();

    // Per-book access set by other mods (API), stored per save. kDefault removes the override.
    std::optional<core::Access> FindAccess(RE::FormID a_book);
    void                        SetAccess(RE::FormID a_book, core::Access a_access);

    // Bookmarks per book, stored per save. Empty removes them.
    core::Bookmarks FindBookmarks(RE::FormID a_book);
    void            SetBookmarks(RE::FormID a_book, core::Bookmarks a_marks);

    // Notes pinned to books, from a save made before Side Notes ("NOTS"): kept and written back until
    // Side Notes takes them (API TakeLegacyNotePins), then forgotten. (book, note) pairs.
    std::vector<std::pair<RE::FormID, RE::FormID>> TakeLegacyNotePins();
    [[nodiscard]] std::size_t                      LegacyNotePinCount();
}
