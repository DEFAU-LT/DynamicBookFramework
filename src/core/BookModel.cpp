#include "core/BookModel.h"

#include <algorithm>
#include <cstdlib>

namespace core
{
    BookModel::BookModel(RichText a_doc, bool a_isNote) :
        _doc(std::move(a_doc)),
        _isNote(a_isNote)
    {}

    void BookModel::Paginate(const Measurer& a_measure, std::size_t a_fromPage)
    {
        if (a_fromPage >= _pageStarts.size()) {
            a_fromPage = _pageStarts.empty() ? 0 : _pageStarts.size() - 1;
        }
        std::size_t start = _pageStarts.empty() ? 0 : _pageStarts[a_fromPage];
        _pageStarts.resize(a_fromPage);

        const std::size_t len = _doc.text.size();
        do {
            _pageStarts.push_back(start);

            std::size_t segEnd = _doc.text.find(kPageBreak, start);
            if (segEnd == std::u16string::npos) {
                segEnd = len;
            }
            const std::size_t chunkLen = std::min(segEnd - start, kMaxChunk);

            std::size_t fit = 0;
            if (chunkLen > 0) {
                fit = a_measure(_doc, start, chunkLen);
                fit = std::clamp<std::size_t>(fit, 1, chunkLen);
            }

            const std::size_t end = start + fit;
            if (end >= segEnd && segEnd < len) {
                start = segEnd + 1;  // forced break: skip the marker, next page starts after it
                if (start == len) {
                    _pageStarts.push_back(start);  // a break at the very end: the new page, still empty
                    break;
                }
            } else {
                start = end;
            }
        } while (start < len);

        _paginated = true;
    }

    std::size_t BookModel::PageStart(std::size_t a_page) const
    {
        return a_page < _pageStarts.size() ? _pageStarts[a_page] : _doc.text.size();
    }

    std::size_t BookModel::PageEnd(std::size_t a_page) const
    {
        if (a_page >= _pageStarts.size()) {
            return _doc.text.size();
        }
        std::size_t end = a_page + 1 < _pageStarts.size() ? _pageStarts[a_page + 1] : _doc.text.size();
        const std::size_t start = _pageStarts[a_page];
        // A page ending in a forced break owns the marker; keep it out of the page text.
        const std::size_t brk = _doc.text.find(kPageBreak, start);
        if (brk != std::u16string::npos && brk < end) {
            end = brk;
        }
        return end;
    }

    std::u16string BookModel::PageText(std::size_t a_page) const
    {
        if (a_page >= _pageStarts.size()) {
            return {};
        }
        const auto start = PageStart(a_page);
        return _doc.text.substr(start, PageEnd(a_page) - start);
    }

    RichText BookModel::PageRich(std::size_t a_page) const
    {
        if (a_page >= _pageStarts.size()) {
            return {};
        }
        return _doc.Slice(PageStart(a_page), PageEnd(a_page));
    }

    void BookModel::ReplacePage(std::size_t a_page, const RichText& a_content, const Measurer& a_measure)
    {
        if (_pageStarts.empty()) {
            _pageStarts.push_back(0);
        }
        if (a_page >= _pageStarts.size()) {
            return;
        }
        RichText content = a_content;
        for (std::size_t i = content.Size(); i-- > 0;) {
            if (content.text[i] == kPageBreak) {
                content.text.erase(i, 1);
                content.attrs.erase(content.attrs.begin() + static_cast<std::ptrdiff_t>(i));
            }
        }
        _doc.Replace(PageStart(a_page), PageEnd(a_page), content);
        Paginate(a_measure, a_page);
    }

    void BookModel::SetDocument(RichText a_doc, const Measurer& a_measure)
    {
        _doc = std::move(a_doc);
        _pageStarts.clear();
        Paginate(a_measure);
    }

    void BookModel::ReplaceRange(std::size_t a_start, std::size_t a_end, const RichText& a_content, const Measurer& a_measure)
    {
        if (_pageStarts.empty()) {
            _pageStarts.push_back(0);
        }
        a_end = std::min(a_end, _doc.Size());
        a_start = std::min(a_start, a_end);
        const std::size_t page = PageOf(a_start);
        _doc.Replace(a_start, a_end, a_content);
        Paginate(a_measure, page > 0 ? page - 1 : 0);
    }

    std::size_t BookModel::PageOf(std::size_t a_pos, std::optional<std::size_t> a_prefer) const
    {
        if (_pageStarts.empty()) {
            return 0;
        }
        if (a_prefer && *a_prefer < _pageStarts.size() && PageStart(*a_prefer) <= a_pos && a_pos <= PageEnd(*a_prefer)) {
            return *a_prefer;
        }
        // last page whose start is <= pos
        const auto it = std::upper_bound(_pageStarts.begin(), _pageStarts.end(), a_pos);
        // (a position on a forced page break itself is the end of the page that break closes)
        return it == _pageStarts.begin() ? 0 : static_cast<std::size_t>(it - _pageStarts.begin()) - 1;
    }

    bool BookModel::TurnPage(int a_delta)
    {
        const long long newLeft = static_cast<long long>(_left) + a_delta;
        if (newLeft < 0 || newLeft >= static_cast<long long>(PageCount())) {
            return false;
        }
        const std::size_t step = static_cast<std::size_t>(std::abs(a_delta));
        const std::size_t maxTurnable = step == 1 ? 1 : kSlots;

        _left = static_cast<std::size_t>(newLeft);
        if (_left < _setIndex) {
            _setIndex = _setIndex >= step ? _setIndex - step : 0;
        } else if (_left >= _setIndex + maxTurnable) {
            _setIndex += step;
        }
        return true;
    }

    std::optional<std::size_t> BookModel::PageForSlot(std::size_t a_slot) const
    {
        const std::size_t page = _setIndex + a_slot;
        if (a_slot >= kSlots || page >= PageCount()) {
            return std::nullopt;
        }
        return page;
    }

    std::optional<std::size_t> BookModel::SlotForPage(std::size_t a_page) const
    {
        if (a_page < _setIndex || a_page >= _setIndex + kSlots) {
            return std::nullopt;
        }
        return a_page - _setIndex;
    }
}
