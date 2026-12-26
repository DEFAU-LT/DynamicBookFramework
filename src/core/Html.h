#pragma once

// Flash HTML <-> RichText.
//
// ImportHtml reads both vanilla book descriptions and what Flash returns from TextField.htmlText:
//   <p>/<div align>, <br>, literal newlines  -> paragraphs (with alignment)
//   <font face size color ...>, <b>, <i>, <u> -> character styles
//   <img src width height>                    -> inline images
//   [pagebreak] alone on a line, <pagebreak>  -> page break
//   entities (&lt; &#65; ...)                 -> characters
//   anything else (<textformat>, <alias=...>, <hr>) is dropped, as Flash does
// ExportHtml writes a range as Flash HTML for a page field (one <P> per paragraph). The range must
// not contain page breaks (a page never does).

#include "core/RichText.h"

#include <string>
#include <string_view>

namespace core
{
    // a_trimEnd: drop trailing whitespace and empty paragraphs (vanilla descriptions end with blank lines).
    RichText ImportHtml(std::u16string_view a_html, bool a_trimEnd = true);

    // A book's text given by another mod: what kBookExport wrote (GetText) comes back exactly, with the
    // empty lines and pages at its end (a drawing may be on them); any other text is trimmed.
    RichText ImportBook(std::u16string_view a_html);

    // Our bold / italic copies of the book fonts (DBF_Books / DBF_Handwritten, embedded in book.swf)
    // are only used while the vanilla font is active; with a font mod, bold / italic text stays in
    // the player's font.
    struct ExportOptions
    {
        bool booksCopies{ true };
        bool handwrittenCopies{ true };
        bool pageBreaks{ false };  // write '\f' as a "[pagebreak]" paragraph (whole books, API)
        // which copies: a font patch's book.swf may hold several (DBF_Books2...: the font mod's choices),
        // book.swf names the one that matches (the strings must outlive the options)
        std::u16string_view booksFace{ u"DBF_Books" };
        std::u16string_view handwrittenFace{ u"DBF_Handwritten" };
    };

    // A whole book for other mods: vanilla font names, page breaks kept. ImportHtml reads it back.
    inline constexpr ExportOptions kBookExport{ false, false, true };

    std::u16string ExportHtml(const RichText& a_text, std::size_t a_start, std::size_t a_end, const ExportOptions& a_options = {});
    inline std::u16string ExportHtml(const RichText& a_text) { return ExportHtml(a_text, 0, a_text.Size()); }

    // Reads an edited page back from Flash: htmlText for formatting, text (TextField.text) as the
    // authority for the characters. Flash closes the last paragraph in htmlText even when its text has
    // no final '\r'; that extra break is removed. If the two disagree, the plain text is used with the
    // style of a_fallbackStyle and a_ok is set to false, so no typed character is ever lost.
    RichText ImportFlashPage(std::u16string_view a_htmlText, std::u16string_view a_plainText, const CharStyle& a_fallbackStyle, bool& a_ok);

    // Flash input fields use '\r' for newlines; documents use '\n'.
    std::u16string NormalizeNewlines(std::u16string_view a_text);

    // Clipboard (other programs): paragraphs and page breaks as "\r\n", images left out.
    std::u16string ToClipboardText(const RichText& a_text);
    // Plain text from the clipboard, in one style (the style at the caret) and alignment.
    RichText FromClipboardText(std::u16string_view a_text, const CharStyle& a_style, Align a_align);

    // Text as Flash's TextField.text shows it: paragraph breaks '\r', images ' '.
    std::u16string FlashPlainText(const RichText& a_text, std::size_t a_start, std::size_t a_end);
}
