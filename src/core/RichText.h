#pragma once

// Formatted text: the content of a book.
//
// One UTF-16 character per position, with a parallel attribute per character:
//   ordinary character        -> index into styles (font face, size, colour, bold, ...)
//   kParagraph / kPageBreak   -> alignment of the paragraph this character ends
//   kImage                    -> index into images (src, width, height)
// The last paragraph has no terminator; its alignment is tailAlign.
//
// Positions match Flash 1:1 (verified in game): an inline image is one character and a paragraph
// break is one character ('\r' in Flash, kParagraph here). So page offsets measured by Flash are
// positions in this text.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace core
{
    inline constexpr char16_t kParagraph = u'\n';
    inline constexpr char16_t kPageBreak = u'\f';
    inline constexpr char16_t kImage = u'￼';  // object replacement character

    inline bool IsTerminator(char16_t a_c) { return a_c == kParagraph || a_c == kPageBreak; }

    enum class Align : std::uint8_t
    {
        kLeft,
        kCenter,
        kRight,
        kJustify
    };

    // Ink drawn over the text (Flash has no strikethrough). Travels through Flash as a link:
    // <A HREF="dbf:cross"> / <A HREF="dbf:black">, which book.swf reads to draw the ink.
    enum class InkMark : std::uint8_t
    {
        kNone,
        kCrossed,
        kBlacked
    };

    struct CharStyle
    {
        static constexpr std::uint32_t kNoColor = 0xFFFFFFFF;

        std::u16string face;               // empty = the page's default font
        std::uint16_t  size{ 0 };          // 0 = default size
        std::uint32_t  color{ kNoColor };  // 0xRRGGBB
        bool           bold{ false };
        bool           italic{ false };
        bool           underline{ false };
        InkMark        ink{ InkMark::kNone };  // crossed / blacked out (drawn by book.swf)
        std::u16string extra;                  // other <font> attributes, verbatim (letterspacing='-1' ...)

        friend bool operator==(const CharStyle&, const CharStyle&) = default;
    };

    struct Image
    {
        std::u16string src;
        std::uint16_t  width{ 0 };   // 0 = natural size
        std::uint16_t  height{ 0 };

        friend bool operator==(const Image&, const Image&) = default;
    };

    class RichText
    {
    public:
        // Raw data (read freely; modify through the functions below).
        std::u16string             text;
        std::vector<std::uint32_t> attrs;   // same length as text
        std::vector<CharStyle>     styles;  // index 0 is always the default style
        std::vector<Image>         images;
        Align                      tailAlign{ Align::kLeft };

        RichText();

        // Unformatted text: '\n' / '\r' paragraphs (left aligned), '\f' page breaks, default style.
        static RichText Plain(std::u16string_view a_text);

        [[nodiscard]] std::size_t Size() const noexcept { return text.size(); }
        [[nodiscard]] bool        Empty() const noexcept { return text.empty(); }

        std::uint32_t Intern(const CharStyle& a_style);
        std::uint32_t Intern(const Image& a_image);

        void AppendText(std::u16string_view a_text, const CharStyle& a_style);
        void AppendImage(const Image& a_image);
        void AppendTerminator(char16_t a_terminator, Align a_paragraphAlign);

        [[nodiscard]] const CharStyle& StyleAt(std::size_t a_pos) const;  // ordinary characters only
        [[nodiscard]] const Image&     ImageAt(std::size_t a_pos) const;  // kImage characters only
        // Alignment of the paragraph containing a_pos (a_pos == Size() -> last paragraph).
        [[nodiscard]] Align ParagraphAlignAt(std::size_t a_pos) const;

        // Copy of [a_start, a_end). Its tailAlign is the alignment of the paragraph containing a_end.
        [[nodiscard]] RichText Slice(std::size_t a_start, std::size_t a_end) const;

        // Replaces [a_start, a_end) with a_fragment. The fragment's tailAlign becomes the alignment of
        // the paragraph that continues after the inserted text.
        void Replace(std::size_t a_start, std::size_t a_end, const RichText& a_fragment);

        // Removes unused table entries (call before saving).
        void Compact();

        // Same text, formatting and images (tables may differ in order).
        [[nodiscard]] bool SameContent(const RichText& a_other) const;

    private:
        void SetParagraphAlignFrom(std::size_t a_pos, Align a_align);
    };
}
