#pragma once

// UTF-8 <-> UTF-16 helpers. Pure C++, no game or Windows headers (unit tested in tests/).

#include <cstddef>
#include <string>
#include <string_view>

namespace core
{
    // Invalid input bytes / lone surrogates become U+FFFD.
    std::u16string ToUtf16(std::string_view a_utf8);
    std::string    ToUtf8(std::u16string_view a_utf16);

    // Number of UTF-16 code units covered by the first a_codePoints code points of a_text.
    // Flash strings index by character, our documents by UTF-16 unit; this converts between them.
    std::size_t CodePointsToUnits(std::u16string_view a_text, std::size_t a_codePoints);
    std::size_t CountCodePoints(std::u16string_view a_text);
}
