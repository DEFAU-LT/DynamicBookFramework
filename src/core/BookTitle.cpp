#include "core/BookTitle.h"

#include "core/RichText.h"
#include "core/Utf.h"

namespace core
{
    namespace
    {
        bool IsSpace(char16_t a_c) { return a_c == u' ' || a_c == u'\t' || a_c == u' ' || a_c == u'　'; }
    }

    std::u16string TitleFromText(std::u16string_view a_text, std::size_t a_max)
    {
        std::u16string line;
        for (const char16_t c : a_text) {
            if (c == kParagraph || c == u'\r' || c == kPageBreak) {
                if (!line.empty()) {
                    break;
                }
                continue;
            }
            if (c == kImage || c < 0x20) {
                continue;
            }
            if (IsSpace(c)) {
                if (!line.empty() && line.back() != u' ') {
                    line += u' ';  // runs of spaces read as one
                }
                continue;
            }
            line += c;
        }
        while (!line.empty() && line.back() == u' ') {
            line.pop_back();
        }
        if (CountCodePoints(line) <= a_max) {
            return line;
        }
        const std::size_t units = CodePointsToUnits(line, a_max);
        std::u16string    cut = line.substr(0, units);
        const bool        wordEnds = line[units] == u' ';  // the cut already falls between words
        if (const auto space = cut.rfind(u' '); !wordEnds && space != std::u16string::npos && space >= cut.size() / 2) {
            cut.resize(space);  // a whole word, unless that would leave too little
        }
        while (!cut.empty() && (cut.back() == u' ' || cut.back() == u',' || cut.back() == u'.' || cut.back() == u';' || cut.back() == u':')) {
            cut.pop_back();
        }
        return cut + u"...";
    }
}
