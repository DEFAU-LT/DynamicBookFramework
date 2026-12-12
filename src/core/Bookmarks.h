#pragma once

// Bookmarks: ribbons in a book (docs/Design.md 10e). They point at a place in the text, not at a
// page number, so they stay with their passage when pages move (writing, other fonts, mods
// changing the text). Pure C++, unit tested.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace core
{
    struct Bookmark
    {
        std::size_t    position{ 0 };  // UTF-16 offset in the book text: the bookmark is just before this character
        std::u16string label;          // optional, shown by the book menu
        std::uint32_t  color{ 0 };     // 0xRRGGBB; 0 = the book menu's default

        friend bool operator==(const Bookmark&, const Bookmark&) = default;
    };

    using Bookmarks = std::vector<Bookmark>;  // sorted by position

    // Inserts sorted; returns the new bookmark's index.
    std::size_t Insert(Bookmarks& a_marks, Bookmark a_mark);

    // The text changed from a_before to a_after: move every bookmark with its text. A bookmark sticks
    // to the text right after it: anything inserted in front of it, also exactly at its spot, pushes it
    // along; when its text is deleted it stays where the text was. A bookmark at the very end of the
    // book stays at the start of what is written there.
    void FollowEdit(Bookmarks& a_marks, std::u16string_view a_before, std::u16string_view a_after);
}
