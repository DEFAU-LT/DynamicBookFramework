#include "core/RichText.h"

#include <algorithm>
#include <unordered_map>

namespace core
{
    RichText::RichText()
    {
        styles.emplace_back();  // default style
    }

    RichText RichText::Plain(std::u16string_view a_text)
    {
        RichText out;
        for (std::size_t i = 0; i < a_text.size(); ++i) {
            const char16_t c = a_text[i];
            if (c == u'\r' || c == kParagraph) {
                out.AppendTerminator(kParagraph, Align::kLeft);
                if (c == u'\r' && i + 1 < a_text.size() && a_text[i + 1] == u'\n') ++i;
            } else if (c == kPageBreak) {
                out.AppendTerminator(kPageBreak, Align::kLeft);
            } else if (c != kImage) {
                out.text.push_back(c);
                out.attrs.push_back(0);
            }
        }
        return out;
    }

    std::uint32_t RichText::Intern(const CharStyle& a_style)
    {
        const auto it = std::find(styles.begin(), styles.end(), a_style);
        if (it != styles.end()) {
            return static_cast<std::uint32_t>(it - styles.begin());
        }
        styles.push_back(a_style);
        return static_cast<std::uint32_t>(styles.size() - 1);
    }

    std::uint32_t RichText::Intern(const Image& a_image)
    {
        const auto it = std::find(images.begin(), images.end(), a_image);
        if (it != images.end()) {
            return static_cast<std::uint32_t>(it - images.begin());
        }
        images.push_back(a_image);
        return static_cast<std::uint32_t>(images.size() - 1);
    }

    void RichText::AppendText(std::u16string_view a_text, const CharStyle& a_style)
    {
        const auto id = Intern(a_style);
        for (const char16_t c : a_text) {
            if (IsTerminator(c) || c == kImage) {
                continue;  // control characters only enter through their own functions
            }
            text.push_back(c);
            attrs.push_back(id);
        }
    }

    void RichText::AppendImage(const Image& a_image)
    {
        text.push_back(kImage);
        attrs.push_back(Intern(a_image));
    }

    void RichText::AppendTerminator(char16_t a_terminator, Align a_paragraphAlign)
    {
        text.push_back(IsTerminator(a_terminator) ? a_terminator : kParagraph);
        attrs.push_back(static_cast<std::uint32_t>(a_paragraphAlign));
    }

    const CharStyle& RichText::StyleAt(std::size_t a_pos) const
    {
        const auto id = a_pos < attrs.size() ? attrs[a_pos] : 0;
        return id < styles.size() ? styles[id] : styles[0];
    }

    const Image& RichText::ImageAt(std::size_t a_pos) const
    {
        static const Image kNone{};
        const auto         id = a_pos < attrs.size() ? attrs[a_pos] : 0;
        return id < images.size() ? images[id] : kNone;
    }

    Align RichText::ParagraphAlignAt(std::size_t a_pos) const
    {
        for (std::size_t i = a_pos; i < text.size(); ++i) {
            if (IsTerminator(text[i])) {
                return static_cast<Align>(attrs[i]);
            }
        }
        return tailAlign;
    }

    RichText RichText::Slice(std::size_t a_start, std::size_t a_end) const
    {
        a_end = std::min(a_end, text.size());
        a_start = std::min(a_start, a_end);
        RichText out;
        out.styles = styles;
        out.images = images;
        out.text = text.substr(a_start, a_end - a_start);
        out.attrs.assign(attrs.begin() + static_cast<std::ptrdiff_t>(a_start), attrs.begin() + static_cast<std::ptrdiff_t>(a_end));
        out.tailAlign = ParagraphAlignAt(a_end);
        out.Compact();
        return out;
    }

    void RichText::Replace(std::size_t a_start, std::size_t a_end, const RichText& a_fragment)
    {
        a_end = std::min(a_end, text.size());
        a_start = std::min(a_start, a_end);

        std::vector<std::uint32_t> mapped(a_fragment.attrs.size());
        for (std::size_t i = 0; i < a_fragment.text.size(); ++i) {
            const char16_t c = a_fragment.text[i];
            const auto     a = a_fragment.attrs[i];
            if (IsTerminator(c)) {
                mapped[i] = a;
            } else if (c == kImage) {
                mapped[i] = a < a_fragment.images.size() ? Intern(a_fragment.images[a]) : Intern(Image{});
            } else {
                mapped[i] = a < a_fragment.styles.size() ? Intern(a_fragment.styles[a]) : 0;
            }
        }

        text.replace(a_start, a_end - a_start, a_fragment.text);
        attrs.erase(attrs.begin() + static_cast<std::ptrdiff_t>(a_start), attrs.begin() + static_cast<std::ptrdiff_t>(a_end));
        attrs.insert(attrs.begin() + static_cast<std::ptrdiff_t>(a_start), mapped.begin(), mapped.end());
        SetParagraphAlignFrom(a_start + a_fragment.text.size(), a_fragment.tailAlign);
    }

    void RichText::SetParagraphAlignFrom(std::size_t a_pos, Align a_align)
    {
        for (std::size_t i = a_pos; i < text.size(); ++i) {
            if (IsTerminator(text[i])) {
                attrs[i] = static_cast<std::uint32_t>(a_align);
                return;
            }
        }
        tailAlign = a_align;
    }

    void RichText::Compact()
    {
        std::vector<CharStyle>                       newStyles{ CharStyle{} };
        std::vector<Image>                           newImages;
        std::unordered_map<std::uint32_t, std::uint32_t> styleMap, imageMap;
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char16_t c = text[i];
            auto&          a = attrs[i];
            if (IsTerminator(c)) {
                continue;
            }
            if (c == kImage) {
                const auto [it, added] = imageMap.try_emplace(a, 0);
                if (added) {
                    newImages.push_back(a < images.size() ? images[a] : Image{});
                    it->second = static_cast<std::uint32_t>(newImages.size() - 1);
                }
                a = it->second;
            } else {
                const auto [it, added] = styleMap.try_emplace(a, 0);
                if (added) {
                    const CharStyle& s = a < styles.size() ? styles[a] : styles[0];
                    const auto       found = std::find(newStyles.begin(), newStyles.end(), s);
                    if (found != newStyles.end()) {
                        it->second = static_cast<std::uint32_t>(found - newStyles.begin());
                    } else {
                        newStyles.push_back(s);
                        it->second = static_cast<std::uint32_t>(newStyles.size() - 1);
                    }
                }
                a = it->second;
            }
        }
        styles = std::move(newStyles);
        images = std::move(newImages);
    }

    bool RichText::SameContent(const RichText& a_other) const
    {
        if (text != a_other.text || tailAlign != a_other.tailAlign) {
            return false;
        }
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char16_t c = text[i];
            if (IsTerminator(c)) {
                if (attrs[i] != a_other.attrs[i]) return false;
            } else if (c == kImage) {
                if (!(ImageAt(i) == a_other.ImageAt(i))) return false;
            } else if (!(StyleAt(i) == a_other.StyleAt(i))) {
                return false;
            }
        }
        return true;
    }
}
