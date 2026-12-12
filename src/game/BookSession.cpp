#include "game/BookSession.h"

#include "Settings.h"
#include "core/Utf.h"
#include "game/Flash.h"

namespace game
{
    namespace
    {
        std::int64_t Now() { return std::chrono::steady_clock::now().time_since_epoch().count(); }

        std::int64_t After(std::chrono::milliseconds a_ms)
        {
            return (std::chrono::steady_clock::now() + a_ms).time_since_epoch().count();
        }

        void SetTextInput(bool& a_state, bool a_on)
        {
            if (a_state == a_on) {
                return;
            }
            if (auto* controls = RE::ControlMap::GetSingleton()) {
                controls->AllowTextInput(a_on);
                a_state = a_on;
            }
        }
    }

    // ------------------------------------------------------------------ book.swf natives

    void BookSession::OnBookOpen(std::u16string_view a_html, bool a_isNote)
    {
        std::scoped_lock lock(_lock);

        const auto* book = RE::BookMenu::GetTargetForm();
        _bookID = book ? book->GetFormID() : 0;

        std::u16string text;
        if (const auto it = _edited.find(_bookID); _bookID != 0 && it != _edited.end()) {
            text = it->second;
        } else {
            text = core::HtmlToText(a_html);
        }

        _model = core::BookModel(std::move(text), a_isNote);
        _editing = false;
        _editPage = 0;
        _open = true;

        logger::info("Book opened: {:08X} '{}' note={} chars={}{}", _bookID, book ? book->GetName() : "?", a_isNote,
            _model.Text().size(), _edited.contains(_bookID) ? " (edited copy)" : "");

        // Pagination needs MeasurePage in AS; we are inside an AS call right now, so defer.
        SKSE::GetTaskInterface()->AddUITask([] { Get().PaginateAll(); });
    }

    std::u16string BookSession::GetSlotText(std::size_t a_slot)
    {
        std::scoped_lock lock(_lock);
        if (!_open || !_model.IsPaginated()) {
            return {};
        }
        const auto page = _model.PageForSlot(a_slot);
        return page ? _model.PageText(*page) : std::u16string{};
    }

    bool BookSession::TurnPage(int a_delta)
    {
        std::scoped_lock lock(_lock);
        if (!_open || _editing) {
            return false;
        }
        const bool ok = _model.TurnPage(a_delta);
        if (Settings::Get().debug) {
            logger::info("TurnPage({}) -> {} left={} set={}", a_delta, ok, _model.LeftPage(), _model.SetIndex());
        }
        return ok;
    }

    void BookSession::PrepForClose()
    {
        std::scoped_lock lock(_lock);
        _model.PrepForClose();
    }

    // ------------------------------------------------------------------ UI side

    void BookSession::PaginateAll()
    {
        std::scoped_lock lock(_lock);
        auto*            movie = Flash::BookMovie();
        if (!_open || !movie) {
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        _model.Paginate(Flash::MakeMeasurer(movie));
        Flash::RefreshSlots(movie);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        logger::info("Paginated: {} pages in {} ms", _model.PageCount(), ms);
    }

    void BookSession::BeginEdit()
    {
        std::scoped_lock lock(_lock);
        auto*            movie = Flash::BookMovie();
        if (!_open || _editing || !movie || !_model.IsPaginated()) {
            CaptureFor(250ms);
            return;
        }

        const std::size_t page = _model.LeftPage();
        const auto        slot = _model.SlotForPage(page);
        if (!slot) {
            logger::warn("BeginEdit: left page {} is not in a slot", page);
            CaptureFor(250ms);
            return;
        }

        SetTextInput(_textInput, true);
        Flash::SetFocus(movie, true);
        const auto caret = core::CountCodePoints(_model.PageText(page));
        if (!Flash::BeginEdit(movie, *slot, caret)) {
            logger::warn("BeginEdit: book.swf refused (slot {})", *slot);
            Flash::SetFocus(movie, false);
            SetTextInput(_textInput, false);
            CaptureFor(250ms);
            return;
        }

        _editPage = page;
        _editing = true;
        logger::info("Editing page {} (slot {})", page, *slot);
    }

    void BookSession::EndEdit()
    {
        std::scoped_lock lock(_lock);
        if (!_editing) {
            return;
        }
        auto* movie = Flash::BookMovie();
        const auto text = Flash::EndEdit(movie);
        _editing = false;

        if (text) {
            const auto before = _model.PageCount();
            _model.ReplacePage(_editPage, *text, Flash::MakeMeasurer(movie));
            if (_bookID != 0) {
                _edited[_bookID] = _model.Text();
            }
            Flash::RefreshSlots(movie);
            logger::info("Edit committed: page {} now {} chars, pages {} -> {}", _editPage, _model.PageText(_editPage).size(),
                before, _model.PageCount());
        } else {
            logger::warn("EndEdit: no text returned from book.swf");
        }

        Flash::SetFocus(movie, false);
        SetTextInput(_textInput, false);
        CaptureFor(300ms);  // the Esc/Enter that ended editing must not reach the menu
    }

    void BookSession::OnMenuClose()
    {
        std::scoped_lock lock(_lock);
        if (!_open) {
            return;
        }
        EndEdit();
        SetTextInput(_textInput, false);
        _open = false;
        _captureUntil = 0;
        logger::info("Book closed");
    }

    // ------------------------------------------------------------------ input side

    bool BookSession::IsCapturingInput() const
    {
        return _editing.load() || Now() < _captureUntil.load();
    }

    void BookSession::CaptureFor(std::chrono::milliseconds a_grace)
    {
        _captureUntil = After(a_grace);
    }

    void BookSession::RequestBeginEdit()
    {
        if (!_open || _editing) {
            return;
        }
        CaptureFor(1000ms);  // swallow the menu's reaction to this key until BeginEdit runs
        SKSE::GetTaskInterface()->AddUITask([] { Get().BeginEdit(); });
    }

    void BookSession::RequestEndEdit()
    {
        if (!_editing) {
            return;
        }
        CaptureFor(1000ms);
        SKSE::GetTaskInterface()->AddUITask([] { Get().EndEdit(); });
    }
}
