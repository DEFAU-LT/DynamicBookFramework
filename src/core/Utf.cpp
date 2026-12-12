#include "core/Utf.h"

namespace core
{
    namespace
    {
        constexpr char32_t kReplacement = 0xFFFD;

        bool IsHighSurrogate(char16_t c) { return c >= 0xD800 && c <= 0xDBFF; }
        bool IsLowSurrogate(char16_t c) { return c >= 0xDC00 && c <= 0xDFFF; }

        void AppendUtf16(std::u16string& a_out, char32_t a_cp)
        {
            if (a_cp >= 0x10000) {
                a_cp -= 0x10000;
                a_out.push_back(static_cast<char16_t>(0xD800 + (a_cp >> 10)));
                a_out.push_back(static_cast<char16_t>(0xDC00 + (a_cp & 0x3FF)));
            } else {
                a_out.push_back(static_cast<char16_t>(a_cp));
            }
        }

        void AppendUtf8(std::string& a_out, char32_t a_cp)
        {
            if (a_cp < 0x80) {
                a_out.push_back(static_cast<char>(a_cp));
            } else if (a_cp < 0x800) {
                a_out.push_back(static_cast<char>(0xC0 | (a_cp >> 6)));
                a_out.push_back(static_cast<char>(0x80 | (a_cp & 0x3F)));
            } else if (a_cp < 0x10000) {
                a_out.push_back(static_cast<char>(0xE0 | (a_cp >> 12)));
                a_out.push_back(static_cast<char>(0x80 | ((a_cp >> 6) & 0x3F)));
                a_out.push_back(static_cast<char>(0x80 | (a_cp & 0x3F)));
            } else {
                a_out.push_back(static_cast<char>(0xF0 | (a_cp >> 18)));
                a_out.push_back(static_cast<char>(0x80 | ((a_cp >> 12) & 0x3F)));
                a_out.push_back(static_cast<char>(0x80 | ((a_cp >> 6) & 0x3F)));
                a_out.push_back(static_cast<char>(0x80 | (a_cp & 0x3F)));
            }
        }
    }

    std::u16string ToUtf16(std::string_view a_utf8)
    {
        std::u16string out;
        out.reserve(a_utf8.size());
        std::size_t i = 0;
        const std::size_t n = a_utf8.size();
        while (i < n) {
            const auto b0 = static_cast<unsigned char>(a_utf8[i]);
            std::size_t len = 0;
            char32_t    cp = 0;
            if (b0 < 0x80) {
                len = 1;
                cp = b0;
            } else if ((b0 & 0xE0) == 0xC0) {
                len = 2;
                cp = b0 & 0x1F;
            } else if ((b0 & 0xF0) == 0xE0) {
                len = 3;
                cp = b0 & 0x0F;
            } else if ((b0 & 0xF8) == 0xF0) {
                len = 4;
                cp = b0 & 0x07;
            } else {
                out.push_back(static_cast<char16_t>(kReplacement));
                ++i;
                continue;
            }
            if (i + len > n) {
                out.push_back(static_cast<char16_t>(kReplacement));
                break;
            }
            bool ok = true;
            for (std::size_t k = 1; k < len; ++k) {
                const auto b = static_cast<unsigned char>(a_utf8[i + k]);
                if ((b & 0xC0) != 0x80) {
                    ok = false;
                    break;
                }
                cp = (cp << 6) | (b & 0x3F);
            }
            const bool overlong = (len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000);
            if (!ok || overlong || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
                out.push_back(static_cast<char16_t>(kReplacement));
                ++i;
                continue;
            }
            AppendUtf16(out, cp);
            i += len;
        }
        return out;
    }

    std::string ToUtf8(std::u16string_view a_utf16)
    {
        std::string out;
        out.reserve(a_utf16.size());
        for (std::size_t i = 0; i < a_utf16.size(); ++i) {
            const char16_t c = a_utf16[i];
            if (IsHighSurrogate(c) && i + 1 < a_utf16.size() && IsLowSurrogate(a_utf16[i + 1])) {
                const char32_t cp = 0x10000 + ((static_cast<char32_t>(c) - 0xD800) << 10) + (a_utf16[i + 1] - 0xDC00);
                AppendUtf8(out, cp);
                ++i;
            } else if (IsHighSurrogate(c) || IsLowSurrogate(c)) {
                AppendUtf8(out, kReplacement);
            } else {
                AppendUtf8(out, c);
            }
        }
        return out;
    }

    std::size_t CodePointsToUnits(std::u16string_view a_text, std::size_t a_codePoints)
    {
        std::size_t i = 0;
        for (std::size_t cp = 0; cp < a_codePoints && i < a_text.size(); ++cp) {
            if (IsHighSurrogate(a_text[i]) && i + 1 < a_text.size() && IsLowSurrogate(a_text[i + 1])) {
                i += 2;
            } else {
                ++i;
            }
        }
        return i;
    }

    std::size_t CountCodePoints(std::u16string_view a_text)
    {
        std::size_t count = 0;
        for (std::size_t i = 0; i < a_text.size(); ++i, ++count) {
            if (IsHighSurrogate(a_text[i]) && i + 1 < a_text.size() && IsLowSurrogate(a_text[i + 1])) {
                ++i;
            }
        }
        return count;
    }
}
