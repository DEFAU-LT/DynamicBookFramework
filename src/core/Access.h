#pragma once

// Who may change a book (docs/Design.md 10d). Books that already have text when found (lore books,
// notes, letters) follow the ini setting iLoreBooks; blank books are always editable. Mods can
// override any book through the API (stored per save).

#include "core/RichText.h"

namespace core
{
    enum class Access : std::int8_t
    {
        kDefault = -1,  // per-book override only: use the ini setting
        kFull = 0,      // change anything
        kAppend = 1,    // the original text is locked: write after it, format it, scratch it
        kReadOnly = 2,  // no writing at all
    };

    [[nodiscard]] const char* ToString(Access a_access);

    // True if the book has any visible text or image (not only spaces / empty paragraphs).
    [[nodiscard]] bool HasWriting(const RichText& a_doc);

    // How much of the start of a_current is still the book's original text (formatting may differ).
    // This part is locked in kAppend books. Normally the whole original; shorter only if the book was
    // edited freely before the setting was changed.
    [[nodiscard]] std::size_t LockedLength(const RichText& a_original, const RichText& a_current);
}
