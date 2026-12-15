#pragma once

// Book text and access for the API, from any thread. The open book is changed through the
// BookSession on the main thread (next frame); other books directly in Storage.

#include "core/Access.h"
#include "core/Bookmarks.h"
#include "core/RichText.h"

namespace engine::Books
{
    [[nodiscard]] bool IsBook(RE::FormID a_book);

    // Main thread. A new book looking like a_template (a book form), titled a_title, empty, owned by
    // the save. 0 if a_template is not a book or the game could not make the form.
    RE::FormID CreateBook(RE::FormID a_template, std::string_view a_title);

    // The text the book came with (its description in the plugin).
    [[nodiscard]] std::optional<core::RichText> Original(RE::FormID a_book);
    // What the book says now: the player's / a mod's version, else the original.
    [[nodiscard]] std::optional<core::RichText> Current(RE::FormID a_book);

    // Per-book setting if a mod set one, else iLoreBooks for books that came with text.
    [[nodiscard]] core::Access AccessFor(RE::FormID a_book, const core::RichText& a_original, bool* a_byMod = nullptr);

    bool SetText(RE::FormID a_book, core::RichText a_doc);
    bool Append(RE::FormID a_book, core::RichText a_more);
    bool Reset(RE::FormID a_book);
    bool SetAccess(RE::FormID a_book, core::Access a_access);

    // --- bookmarks ---
    struct BookmarkInfo
    {
        core::Bookmark             mark;
        std::optional<std::size_t> page;  // when the book is open
    };
    [[nodiscard]] std::vector<BookmarkInfo> ListBookmarks(RE::FormID a_book);
    // Open book only. a_page nullopt: the left page. Returns the index (an existing one if the page has one).
    std::optional<std::size_t> AddBookmark(RE::FormID a_book, std::optional<std::size_t> a_page, std::u16string a_label, std::uint32_t a_color);
    bool                       RemoveBookmark(RE::FormID a_book, std::size_t a_index);
    bool                       GoToBookmark(std::size_t a_index);  // open book
    // A bookmark at a position in the text (the writing cursor). Returns its index (an existing one there).
    std::optional<std::size_t> AddBookmarkAt(RE::FormID a_book, std::size_t a_position, std::u16string a_label, std::uint32_t a_color);
    // Shortcuts (main thread). Writing: at / to the cursor. Reading: the open spread's bookmark on / off;
    // turn to the next bookmark.
    void ToggleBookmarkHere();
    void GoToNextBookmark();

    // a_doc + a_more, starting a new paragraph if a_doc has text that does not end with one.
    void AppendParagraphs(core::RichText& a_doc, const core::RichText& a_more);
}
