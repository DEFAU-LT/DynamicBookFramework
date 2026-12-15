#pragma once

// Byte format of the edited books stored in the SKSE cosave (record 'BOOK').
// Pure C++ so it is unit tested; engine/Storage only moves the bytes in and out of SKSE.
// All integers little endian; str = u32 byte length + UTF-8.
//
// Version 2 (current): formatted books
//   u32 count
//   count x {
//     u32 formID
//     u32 styleCount, styleCount x { str face, u16 size, u32 color, u8 flags (1 bold, 2 italic, 4 underline, 8 crossed out, 16 blacked out), str extra }
//     u32 imageCount, imageCount x { str src, u16 width, u16 height }
//     u8  tailAlign
//     str text
//     u32 runCount, runCount x { u32 length, u32 attr }     (attributes, run-length encoded)
//   }
// Version 1 (milestone 2, still read): count x { u32 formID, str text } - plain text.
// formID is the id at save time; the engine remaps it through SKSE (load order changes).

#include "core/Bookmarks.h"
#include "core/RichText.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace core
{
    inline constexpr std::uint32_t kSaveFormatVersion = 2;

    struct StoredBook
    {
        std::uint32_t formID{ 0 };
        RichText      doc;
    };

    std::vector<std::uint8_t> EncodeBooks(std::span<const StoredBook> a_books);

    // nullopt if the bytes are truncated or malformed (nothing is partially returned).
    std::optional<std::vector<StoredBook>> DecodeBooks(std::span<const std::uint8_t> a_bytes, std::uint32_t a_version);

    // Bookmarks per book (cosave record BMRK).
    inline constexpr std::uint32_t kBookmarksVersion = 1;
    struct StoredBookmarks
    {
        std::uint32_t formID{ 0 };
        Bookmarks     marks;
    };
    // Books created in game (cosave record CBOK): which runtime form is which book.
    inline constexpr std::uint32_t kCreatedBooksVersion = 1;
    struct CreatedBook
    {
        std::uint32_t  formID{ 0 };    // runtime form (0xFF......), kept in the save by the engine
        std::uint32_t  templateID{ 0 };  // the book it takes its look from (0: none)
        std::u16string title;
        friend bool    operator==(const CreatedBook&, const CreatedBook&) = default;
    };
    std::vector<std::uint8_t>               EncodeCreatedBooks(std::span<const CreatedBook> a_books);
    std::optional<std::vector<CreatedBook>> DecodeCreatedBooks(std::span<const std::uint8_t> a_bytes, std::uint32_t a_version);

    std::vector<std::uint8_t>                   EncodeBookmarks(std::span<const StoredBookmarks> a_books);
    std::optional<std::vector<StoredBookmarks>> DecodeBookmarks(std::span<const std::uint8_t> a_bytes, std::uint32_t a_version);
}
