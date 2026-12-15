#pragma once

// A book's name from its text (docs/Design.md 10f, blank books): the first line written on it.
// Pure C++, unit tested.

#include <cstddef>
#include <string>
#include <string_view>

namespace core
{
    inline constexpr std::size_t kMaxTitleLength = 40;  // characters; longer first lines end in "..."

    // The first line of a_text with something written on it, spaces trimmed (images and page
    // breaks skipped). Longer than a_max characters: cut at the last space before it, "..." added.
    // Empty when nothing is written.
    std::u16string TitleFromText(std::u16string_view a_text, std::size_t a_max = kMaxTitleLength);
}
