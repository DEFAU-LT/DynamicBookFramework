#pragma once

// The editable model of one open book. Pure C++: no game, Flash or Windows headers.
//
//   document  : the whole book as RichText (formatting, images, '\n' paragraphs, '\f' page breaks)
//   pages     : start offsets into the document, computed by a Measurer (Flash does the real
//               layout and reports how many characters fit on a page)
//   view      : which page is on the left and which 4 pages the render-target slots show.
//               Mirrors vanilla BookMenu.as exactly, because the engine's page-flip animation
//               assumes the vanilla slot window (see docs/BookSystem.md "Page turns").

#include "core/RichText.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace core
{
    // Returns how many characters of a_doc[a_start, a_start + a_length) fit on one page.
    // Values outside [1, a_length] are clamped, so pagination always progresses.
    using Measurer = std::function<std::size_t(const RichText& a_doc, std::size_t a_start, std::size_t a_length)>;

    class BookModel
    {
    public:
        static constexpr std::size_t kSlots = 4;          // render targets 0x69..0x6C
        static constexpr std::size_t kMaxChunk = 4096;    // never send more than this to the measurer

        BookModel() = default;
        BookModel(RichText a_doc, bool a_isNote);
        BookModel(std::u16string_view a_plainText, bool a_isNote) :
            BookModel(RichText::Plain(a_plainText), a_isNote) {}

        [[nodiscard]] const RichText&       Doc() const noexcept { return _doc; }
        [[nodiscard]] const std::u16string& Text() const noexcept { return _doc.text; }
        [[nodiscard]] bool                  IsNote() const noexcept { return _isNote; }

        // Pagination ----------------------------------------------------------------
        // Recomputes page starts from a_fromPage to the end (earlier pages are kept).
        void                      Paginate(const Measurer& a_measure, std::size_t a_fromPage = 0);
        [[nodiscard]] bool        IsPaginated() const noexcept { return _paginated; }
        [[nodiscard]] std::size_t PageCount() const noexcept { return _pageStarts.size(); }
        [[nodiscard]] std::size_t PageStart(std::size_t a_page) const;
        [[nodiscard]] std::size_t PageEnd(std::size_t a_page) const;  // exclusive, excludes a trailing kPageBreak
        [[nodiscard]] std::u16string PageText(std::size_t a_page) const;  // characters only
        [[nodiscard]] RichText       PageRich(std::size_t a_page) const;  // with formatting

        // Editing -------------------------------------------------------------------
        // Replaces the content of a_page and repaginates from that page. Page breaks inside the new
        // content are dropped (typing cannot create a forced break).
        void ReplacePage(std::size_t a_page, const RichText& a_content, const Measurer& a_measure);
        void ReplacePage(std::size_t a_page, std::u16string_view a_plainText, const Measurer& a_measure)
        {
            ReplacePage(a_page, RichText::Plain(a_plainText), a_measure);
        }

        // Replaces the whole document (undo/redo) and repaginates; the view (open pages) stays.
        void SetDocument(RichText a_doc, const Measurer& a_measure);

        // Replaces [a_start, a_end) of the whole book and repaginates from the page before the edit
        // (an edit can let the previous page take more text). Page breaks in a_content are kept.
        void ReplaceRange(std::size_t a_start, std::size_t a_end, const RichText& a_content, const Measurer& a_measure);

        // Page that holds document position a_pos. A position on a page boundary belongs to both the
        // end of one page and the start of the next; a_prefer picks between them when it is one of them.
        [[nodiscard]] std::size_t PageOf(std::size_t a_pos, std::optional<std::size_t> a_prefer = std::nullopt) const;

        // View (vanilla slot window) ------------------------------------------------
        // a_delta is +-2 for books, +-1 for notes. Returns false when the turn is not possible.
        bool TurnPage(int a_delta);
        void PrepForClose() noexcept { _setIndex = _left; }  // vanilla: closing animation renders from the left page

        [[nodiscard]] std::size_t LeftPage() const noexcept { return _left; }
        [[nodiscard]] std::size_t SetIndex() const noexcept { return _setIndex; }
        // Page shown by render-target slot a_slot, if it exists.
        [[nodiscard]] std::optional<std::size_t> PageForSlot(std::size_t a_slot) const;
        // Slot currently holding a_page, if any.
        [[nodiscard]] std::optional<std::size_t> SlotForPage(std::size_t a_page) const;
        // Pages on screen right now: left (and right for books).
        [[nodiscard]] bool IsVisible(std::size_t a_page) const noexcept
        {
            return a_page == _left || (!_isNote && a_page == _left + 1 && a_page < PageCount());
        }

    private:
        RichText                 _doc;
        bool                     _isNote{ false };
        bool                     _paginated{ false };
        std::vector<std::size_t> _pageStarts;  // always non-empty after Paginate
        std::size_t              _left{ 0 };
        std::size_t              _setIndex{ 0 };
    };
}
