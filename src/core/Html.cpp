#include "core/Html.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace core
{
    namespace
    {
        char16_t Lower(char16_t c) { return (c >= u'A' && c <= u'Z') ? static_cast<char16_t>(c - u'A' + u'a') : c; }

        std::u16string LowerStr(std::u16string_view s)
        {
            std::u16string out(s);
            for (auto& c : out) c = Lower(c);
            return out;
        }

        bool IsSpace(char16_t c) { return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == 0xA0; }

        bool EqualsNoCase(std::u16string_view a, std::u16string_view b)
        {
            if (a.size() != b.size()) return false;
            for (std::size_t i = 0; i < a.size(); ++i) {
                if (Lower(a[i]) != Lower(b[i])) return false;
            }
            return true;
        }

        std::optional<std::uint32_t> ParseUInt(std::u16string_view s, int a_base = 10)
        {
            if (s.empty()) return std::nullopt;
            std::uint64_t v = 0;
            for (const char16_t c : s) {
                std::uint32_t d = 0;
                if (c >= u'0' && c <= u'9') d = c - u'0';
                else if (a_base == 16 && Lower(c) >= u'a' && Lower(c) <= u'f') d = Lower(c) - u'a' + 10;
                else return std::nullopt;
                v = v * static_cast<std::uint64_t>(a_base) + d;
                if (v > 0xFFFFFFFFull) return std::nullopt;
            }
            return static_cast<std::uint32_t>(v);
        }

        void AppendCodePoint(std::u16string& a_out, std::uint32_t a_cp)
        {
            if (a_cp == 0 || a_cp > 0x10FFFF || (a_cp >= 0xD800 && a_cp <= 0xDFFF)) {
                a_out.push_back(u'�');
            } else if (a_cp >= 0x10000) {
                a_cp -= 0x10000;
                a_out.push_back(static_cast<char16_t>(0xD800 + (a_cp >> 10)));
                a_out.push_back(static_cast<char16_t>(0xDC00 + (a_cp & 0x3FF)));
            } else {
                a_out.push_back(static_cast<char16_t>(a_cp));
            }
        }

        bool DecodeEntity(std::u16string_view a_body, std::u16string& a_out)
        {
            if (a_body.size() > 1 && a_body[0] == u'#') {
                const bool hex = Lower(a_body[1]) == u'x';
                const auto v = ParseUInt(a_body.substr(hex ? 2 : 1), hex ? 16 : 10);
                if (!v) return false;
                AppendCodePoint(a_out, *v);
                return true;
            }
            static constexpr std::pair<std::u16string_view, char16_t> kNamed[] = {
                { u"lt", u'<' }, { u"gt", u'>' }, { u"amp", u'&' }, { u"quot", u'"' }, { u"apos", u'\'' }, { u"nbsp", 0xA0 }
            };
            for (const auto& [name, ch] : kNamed) {
                if (EqualsNoCase(a_body, name)) {
                    a_out.push_back(ch);
                    return true;
                }
            }
            return false;
        }

        std::u16string DecodeEntities(std::u16string_view a_s)
        {
            std::u16string out;
            for (std::size_t i = 0; i < a_s.size(); ++i) {
                const std::size_t semi = a_s[i] == u'&' ? a_s.find(u';', i + 1) : std::u16string_view::npos;
                if (semi != std::u16string_view::npos && semi - i <= 10 && DecodeEntity(a_s.substr(i + 1, semi - i - 1), out)) {
                    i = semi;
                } else {
                    out.push_back(a_s[i]);
                }
            }
            return out;
        }

        struct Attribute
        {
            std::u16string name;  // lower case
            std::u16string value;
            std::u16string raw;   // as written, for <font> attributes we keep verbatim
        };

        struct Tag
        {
            std::u16string         name;  // lower case, "/p" for closing tags
            std::vector<Attribute> attributes;

            const std::u16string* Find(std::u16string_view a_name) const
            {
                for (const auto& a : attributes) {
                    if (a.name == a_name) return &a.value;
                }
                return nullptr;
            }
        };

        Tag ParseTag(std::u16string_view s)
        {
            Tag         tag;
            std::size_t i = 0;
            auto        skip = [&] { while (i < s.size() && IsSpace(s[i])) ++i; };
            skip();
            if (i < s.size() && s[i] == u'/') {
                tag.name.push_back(u'/');
                ++i;
                skip();
            }
            while (i < s.size() && !IsSpace(s[i]) && s[i] != u'/') {
                tag.name.push_back(Lower(s[i++]));
            }
            while (i < s.size()) {
                skip();
                const std::size_t start = i;
                Attribute         a;
                while (i < s.size() && !IsSpace(s[i]) && s[i] != u'=' && s[i] != u'/') {
                    a.name.push_back(Lower(s[i++]));
                }
                if (a.name.empty()) {
                    ++i;
                    continue;
                }
                skip();
                if (i < s.size() && s[i] == u'=') {
                    ++i;
                    skip();
                    if (i < s.size() && (s[i] == u'\'' || s[i] == u'"')) {
                        const char16_t q = s[i++];
                        while (i < s.size() && s[i] != q) a.value.push_back(s[i++]);
                        if (i < s.size()) ++i;
                    } else {
                        while (i < s.size() && !IsSpace(s[i])) a.value.push_back(s[i++]);
                    }
                }
                a.raw = std::u16string(s.substr(start, i - start));
                a.value = DecodeEntities(a.value);
                tag.attributes.push_back(std::move(a));
            }
            return tag;
        }

        // Book fonts: vanilla only has them in Normal style, so bold / italic runs use our own copies
        // embedded in book.swf (tools/fontgen). In the model a face is stored by its vanilla name;
        // "" is the page default ($SkyrimBooks).
        constexpr std::u16string_view kBooksCopy = u"DBF_Books";
        constexpr std::u16string_view kHandwrittenCopy = u"DBF_Handwritten";

        std::u16string CanonicalFace(std::u16string_view a_face)
        {
            if (a_face == u"$SkyrimBooks" || a_face == u"SkyrimBooks_Gaelic" || a_face.starts_with(kBooksCopy)) {  // DBF_Books, DBF_Books2...
                return {};
            }
            if (a_face == u"$HandwrittenBold" || a_face == u"SkyrimBooks_Handwritten_Bold" || a_face.starts_with(kHandwrittenCopy)) {
                return u"$HandwrittenFont";
            }
            return std::u16string(a_face);
        }

        // Face written to Flash: our styled copy when the run is bold or italic.
        std::u16string_view ExportFace(const CharStyle& a_style, const ExportOptions& a_options)
        {
            if (a_style.bold || a_style.italic) {
                if (a_style.face.empty() && a_options.booksCopies) return a_options.booksFace;
                if (a_style.face == u"$HandwrittenFont" && a_options.handwrittenCopies) return a_options.handwrittenFace;
            }
            return a_style.face;
        }

        std::optional<Align> ParseAlign(const std::u16string* a_value)
        {
            if (!a_value) return std::nullopt;
            const auto v = LowerStr(*a_value);
            if (v == u"center") return Align::kCenter;
            if (v == u"right") return Align::kRight;
            if (v == u"justify") return Align::kJustify;
            if (v == u"left") return Align::kLeft;
            return std::nullopt;
        }

        std::optional<std::uint32_t> ParseColor(std::u16string_view v)
        {
            if (!v.empty() && v[0] == u'#') return ParseUInt(v.substr(1), 16);
            if (v.size() > 2 && v[0] == u'0' && Lower(v[1]) == u'x') return ParseUInt(v.substr(2), 16);
            return std::nullopt;
        }

        // ---- importer ---------------------------------------------------------------

        class Importer
        {
        public:
            RichText Run(std::u16string_view a_html)
            {
                const std::u16string src = NormalizeNewlines(a_html);
                _stack.emplace_back();

                for (std::size_t i = 0; i < src.size(); ++i) {
                    const char16_t c = src[i];
                    if (c == u'<') {
                        const std::size_t close = src.find(u'>', i + 1);
                        if (close == std::u16string::npos) {
                            Text(std::u16string_view(&src[i], 1));
                            continue;
                        }
                        OnTag(ParseTag(std::u16string_view(src).substr(i + 1, close - i - 1)));
                        i = close;
                    } else if (c == u'&') {
                        const std::size_t semi = src.find(u';', i + 1);
                        std::u16string    decoded;
                        if (semi != std::u16string::npos && semi - i <= 10 &&
                            DecodeEntity(std::u16string_view(src).substr(i + 1, semi - i - 1), decoded)) {
                            Text(decoded);
                            i = semi;
                        } else {
                            Text(u"&");
                        }
                    } else if (c == u'\n') {
                        Break(kParagraph);
                    } else {
                        Text(std::u16string_view(&src[i], 1));
                    }
                }
                _out.tailAlign = _align;
                return std::move(_out);
            }

        private:
            CharStyle Current() const
            {
                CharStyle s = _stack.back();
                s.bold = s.bold || _bold > 0;
                s.italic = s.italic || _italic > 0;
                s.underline = s.underline || _underline > 0;
                if (!_inkStack.empty()) s.ink = _inkStack.back();
                return s;
            }

            void Text(std::u16string_view a_text)
            {
                _out.AppendText(a_text, Current());
                _paragraphHasContent = true;
            }

            void Break(char16_t a_kind)
            {
                _out.AppendTerminator(a_kind, _align);
                _paragraphHasContent = false;
            }

            void OnTag(const Tag& a_tag)
            {
                const auto& n = a_tag.name;
                if (n == u"p" || n == u"div") {
                    if (_paragraphHasContent) Break(kParagraph);
                    _align = ParseAlign(a_tag.Find(u"align")).value_or(Align::kLeft);
                } else if (n == u"/p" || n == u"/div") {
                    Break(kParagraph);
                    _align = Align::kLeft;
                } else if (n == u"br" || n == u"br/") {
                    Break(kParagraph);
                } else if (n == u"font") {
                    CharStyle s = _stack.back();
                    for (const auto& a : a_tag.attributes) {
                        if (a.name == u"face") {
                            s.face = CanonicalFace(a.value);
                        } else if (a.name == u"size") {
                            if (const auto v = ParseUInt(a.value)) s.size = static_cast<std::uint16_t>(std::min<std::uint32_t>(*v, 0xFFFF));
                        } else if (a.name == u"color") {
                            if (const auto v = ParseColor(a.value)) s.color = *v & 0xFFFFFF;
                        } else if ((a.name == u"kerning" || a.name == u"letterspacing") && a.value == u"0") {
                            // Flash writes these defaults on every run; not real formatting
                        } else {
                            if (!s.extra.empty()) s.extra.push_back(u' ');
                            s.extra += a.raw;
                        }
                    }
                    _stack.push_back(std::move(s));
                } else if (n == u"/font") {
                    if (_stack.size() > 1) _stack.pop_back();
                } else if (n == u"b") {
                    ++_bold;
                } else if (n == u"/b") {
                    _bold = std::max(0, _bold - 1);
                } else if (n == u"i") {
                    ++_italic;
                } else if (n == u"/i") {
                    _italic = std::max(0, _italic - 1);
                } else if (n == u"u") {
                    ++_underline;
                } else if (n == u"/u") {
                    _underline = std::max(0, _underline - 1);
                } else if (n == u"a") {
                    const auto* href = a_tag.Find(u"href");
                    const auto  v = href ? LowerStr(*href) : std::u16string{};
                    _inkStack.push_back(v == u"dbf:cross" ? InkMark::kCrossed : v == u"dbf:black" ? InkMark::kBlacked : InkMark::kNone);
                } else if (n == u"/a") {
                    if (!_inkStack.empty()) _inkStack.pop_back();
                } else if (n == u"img") {
                    Image img;
                    if (const auto* v = a_tag.Find(u"src")) img.src = *v;
                    if (const auto* v = a_tag.Find(u"width")) img.width = static_cast<std::uint16_t>(ParseUInt(*v).value_or(0));
                    if (const auto* v = a_tag.Find(u"height")) img.height = static_cast<std::uint16_t>(ParseUInt(*v).value_or(0));
                    _out.AppendImage(img);
                    _paragraphHasContent = true;
                } else if (n == u"pagebreak") {
                    Text(u"[pagebreak]");  // resolved with the [pagebreak] lines afterwards
                }
                // everything else (textformat, alias=..., hr, unknown) is dropped like Flash does
            }

            RichText               _out;
            std::vector<CharStyle> _stack;
            int                    _bold{ 0 }, _italic{ 0 }, _underline{ 0 };
            std::vector<InkMark>   _inkStack;  // one entry per open <a>
            Align                  _align{ Align::kLeft };
            bool                   _paragraphHasContent{ false };
        };

        // A paragraph that is only "[pagebreak]" becomes one kPageBreak (its own break and the break
        // before it are swallowed).
        void ApplyPageBreaks(RichText& a_text)
        {
            static constexpr std::u16string_view kTag = u"[pagebreak]";
            std::size_t                          end = a_text.Size();  // end of the paragraph being checked
            while (true) {
                std::size_t start = end;
                while (start > 0 && !IsTerminator(a_text.text[start - 1])) --start;

                std::size_t b = start, e = end;
                while (b < e && IsSpace(a_text.text[b])) ++b;
                while (e > b && IsSpace(a_text.text[e - 1])) --e;
                if (EqualsNoCase(std::u16string_view(a_text.text).substr(b, e - b), kTag)) {
                    const bool        swallowPrev = start > 0 && a_text.text[start - 1] == kParagraph;
                    const std::size_t from = swallowPrev ? start - 1 : start;
                    // swallow this line's own paragraph break, but never an existing page break
                    const std::size_t to = (end < a_text.Size() && a_text.text[end] == kParagraph) ? end + 1 : end;
                    RichText          brk;
                    // the break now ends the paragraph before the [pagebreak] line
                    brk.AppendTerminator(kPageBreak, swallowPrev ? static_cast<Align>(a_text.attrs[from]) : a_text.ParagraphAlignAt(start));
                    brk.tailAlign = a_text.ParagraphAlignAt(to);
                    a_text.Replace(from, to, brk);
                    end = from;  // the previous paragraph now ends at the page break
                    if (end == 0) break;
                } else {
                    if (start == 0) break;
                    end = start - 1;
                }
            }
        }

        void TrimEnd(RichText& a_text)
        {
            while (!a_text.Empty()) {
                const char16_t c = a_text.text.back();
                if (IsTerminator(c)) {
                    a_text.tailAlign = static_cast<Align>(a_text.attrs.back());
                } else if (!IsSpace(c)) {
                    break;
                }
                a_text.text.pop_back();
                a_text.attrs.pop_back();
            }
        }

        const char* AlignName(Align a)
        {
            switch (a) {
            case Align::kCenter: return "CENTER";
            case Align::kRight: return "RIGHT";
            case Align::kJustify: return "JUSTIFY";
            default: return "LEFT";
            }
        }

        void AppendAscii(std::u16string& a_out, std::string_view a_s) { a_out.append(a_s.begin(), a_s.end()); }

        void AppendEscaped(std::u16string& a_out, std::u16string_view a_s, bool a_attribute)
        {
            for (const char16_t c : a_s) {
                switch (c) {
                case u'&': AppendAscii(a_out, "&amp;"); break;
                case u'<': AppendAscii(a_out, "&lt;"); break;
                case u'>': AppendAscii(a_out, "&gt;"); break;
                case u'"':
                    if (a_attribute) {
                        AppendAscii(a_out, "&quot;");
                        break;
                    }
                    [[fallthrough]];
                default: a_out.push_back(c);
                }
            }
        }

        void AppendNumber(std::u16string& a_out, std::uint32_t a_v) { AppendAscii(a_out, std::to_string(a_v)); }

        bool HasFontTag(const CharStyle& s, const ExportOptions& o)
        {
            return !ExportFace(s, o).empty() || s.size != 0 || s.color != CharStyle::kNoColor || !s.extra.empty();
        }

        void OpenStyle(std::u16string& a_out, const CharStyle& s, const ExportOptions& o)
        {
            if (HasFontTag(s, o)) {
                const auto face = ExportFace(s, o);
                AppendAscii(a_out, "<FONT");
                if (!face.empty()) {
                    AppendAscii(a_out, " FACE=\"");
                    AppendEscaped(a_out, face, true);
                    a_out.push_back(u'"');
                }
                if (s.size != 0) {
                    AppendAscii(a_out, " SIZE=\"");
                    AppendNumber(a_out, s.size);
                    a_out.push_back(u'"');
                }
                if (s.color != CharStyle::kNoColor) {
                    char buf[32];
                    std::snprintf(buf, sizeof(buf), " COLOR=\"#%06X\"", s.color & 0xFFFFFF);
                    AppendAscii(a_out, buf);
                }
                if (!s.extra.empty()) {
                    a_out.push_back(u' ');
                    a_out += s.extra;
                }
                a_out.push_back(u'>');
            }
            if (s.ink == InkMark::kCrossed) AppendAscii(a_out, "<A HREF=\"dbf:cross\">");
            if (s.ink == InkMark::kBlacked) AppendAscii(a_out, "<A HREF=\"dbf:black\">");
            if (s.bold) AppendAscii(a_out, "<B>");
            if (s.italic) AppendAscii(a_out, "<I>");
            if (s.underline) AppendAscii(a_out, "<U>");
        }

        void CloseStyle(std::u16string& a_out, const CharStyle& s, const ExportOptions& o)
        {
            if (s.underline) AppendAscii(a_out, "</U>");
            if (s.italic) AppendAscii(a_out, "</I>");
            if (s.bold) AppendAscii(a_out, "</B>");
            if (s.ink != InkMark::kNone) AppendAscii(a_out, "</A>");
            if (HasFontTag(s, o)) AppendAscii(a_out, "</FONT>");
        }
    }

    std::u16string NormalizeNewlines(std::u16string_view a_text)
    {
        std::u16string out;
        out.reserve(a_text.size());
        for (std::size_t i = 0; i < a_text.size(); ++i) {
            if (a_text[i] == u'\r') {
                out.push_back(u'\n');
                if (i + 1 < a_text.size() && a_text[i + 1] == u'\n') ++i;
            } else {
                out.push_back(a_text[i]);
            }
        }
        return out;
    }

    RichText ImportHtml(std::u16string_view a_html, bool a_trimEnd)
    {
        RichText out = Importer().Run(a_html);
        ApplyPageBreaks(out);
        if (a_trimEnd) TrimEnd(out);
        out.Compact();
        return out;
    }

    RichText ImportBook(std::u16string_view a_html)
    {
        if (!a_html.starts_with(u"<P ALIGN=\"")) {
            return ImportHtml(a_html);
        }
        RichText out = ImportHtml(a_html, false);
        if (!out.Empty() && out.text.back() == kParagraph) {  // the </P> that closes the last paragraph
            out.tailAlign = static_cast<Align>(out.attrs.back());
            out.text.pop_back();
            out.attrs.pop_back();
        }
        return out;
    }

    std::u16string ExportHtml(const RichText& a_text, std::size_t a_start, std::size_t a_end, const ExportOptions& a_options)
    {
        a_end = std::min(a_end, a_text.Size());
        a_start = std::min(a_start, a_end);
        std::u16string out;
        std::size_t    i = a_start;
        while (true) {
            std::size_t paraEnd = i;
            while (paraEnd < a_end && !IsTerminator(a_text.text[paraEnd])) ++paraEnd;
            const Align align = paraEnd < a_end ? static_cast<Align>(a_text.attrs[paraEnd]) : a_text.ParagraphAlignAt(a_end);

            AppendAscii(out, "<P ALIGN=\"");
            AppendAscii(out, AlignName(align));
            AppendAscii(out, "\">");
            std::size_t j = i;
            while (j < paraEnd) {
                if (a_text.text[j] == kImage) {
                    const Image& img = a_text.ImageAt(j);
                    AppendAscii(out, "<IMG SRC=\"");
                    AppendEscaped(out, img.src, true);
                    out.push_back(u'"');
                    if (img.width) {
                        AppendAscii(out, " WIDTH=\"");
                        AppendNumber(out, img.width);
                        out.push_back(u'"');
                    }
                    if (img.height) {
                        AppendAscii(out, " HEIGHT=\"");
                        AppendNumber(out, img.height);
                        out.push_back(u'"');
                    }
                    out.push_back(u'>');
                    ++j;
                    continue;
                }
                const std::uint32_t attr = a_text.attrs[j];
                std::size_t         k = j;
                while (k < paraEnd && a_text.text[k] != kImage && a_text.attrs[k] == attr) ++k;
                const CharStyle& s = a_text.StyleAt(j);
                OpenStyle(out, s, a_options);
                AppendEscaped(out, std::u16string_view(a_text.text).substr(j, k - j), false);
                CloseStyle(out, s, a_options);
                j = k;
            }
            AppendAscii(out, "</P>");
            if (paraEnd >= a_end) break;
            if (a_options.pageBreaks && a_text.text[paraEnd] == kPageBreak) {
                AppendAscii(out, "<P ALIGN=\"");
                AppendAscii(out, AlignName(align));
                AppendAscii(out, "\">[pagebreak]</P>");
            }
            i = paraEnd + 1;
        }
        return out;
    }

    std::u16string ToClipboardText(const RichText& a_text)
    {
        std::u16string out;
        for (const char16_t c : a_text.text) {
            if (IsTerminator(c)) {
                out += u"\r\n";
            } else if (c != kImage) {
                out.push_back(c);
            }
        }
        return out;
    }

    RichText FromClipboardText(std::u16string_view a_text, const CharStyle& a_style, Align a_align)
    {
        const std::u16string text = NormalizeNewlines(a_text);
        RichText             out;
        std::size_t          start = 0;
        for (std::size_t i = 0; i <= text.size(); ++i) {
            if (i == text.size() || text[i] == u'\n') {
                std::u16string line = text.substr(start, i - start);
                std::erase_if(line, [](char16_t c) { return c < 0x20 && c != u'\t'; });
                out.AppendText(line, a_style);
                if (i < text.size()) out.AppendTerminator(kParagraph, a_align);
                start = i + 1;
            }
        }
        out.tailAlign = a_align;
        return out;
    }

    std::u16string FlashPlainText(const RichText& a_text, std::size_t a_start, std::size_t a_end)
    {
        a_end = std::min(a_end, a_text.Size());
        std::u16string out;
        for (std::size_t i = std::min(a_start, a_end); i < a_end; ++i) {
            const char16_t c = a_text.text[i];
            out.push_back(IsTerminator(c) ? u'\r' : c == kImage ? u' ' : c);
        }
        return out;
    }

    RichText ImportFlashPage(std::u16string_view a_htmlText, std::u16string_view a_plainText, const CharStyle& a_fallbackStyle, bool& a_ok)
    {
        RichText rich = ImportHtml(a_htmlText, false);
        // Flash closes the last paragraph in htmlText even if its text has no trailing '\r'.
        while (rich.Size() > a_plainText.size() && !rich.Empty() && rich.text.back() == kParagraph) {
            rich.tailAlign = static_cast<Align>(rich.attrs.back());
            rich.text.pop_back();
            rich.attrs.pop_back();
        }
        // Flash reports plain-text newlines as '\r'; images as ' '.
        std::u16string plain(a_plainText);
        for (auto& c : plain) {
            if (c == u'\n') c = u'\r';
        }
        a_ok = FlashPlainText(rich, 0, rich.Size()) == plain;
        if (a_ok) {
            rich.Compact();
            return rich;
        }

        RichText fallback;
        const Align align = rich.Empty() ? Align::kLeft : rich.ParagraphAlignAt(0);
        std::size_t start = 0;
        for (std::size_t i = 0; i <= plain.size(); ++i) {
            if (i == plain.size() || plain[i] == u'\r') {
                fallback.AppendText(std::u16string_view(plain).substr(start, i - start), a_fallbackStyle);
                if (i < plain.size()) fallback.AppendTerminator(kParagraph, align);
                start = i + 1;
            }
        }
        fallback.tailAlign = align;
        return fallback;
    }
}
