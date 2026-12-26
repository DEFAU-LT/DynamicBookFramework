#include "engine/Addons.h"
#include "engine/BookSession.h"

#include "Settings.h"
#include "core/Html.h"
#include "core/Utf.h"
#include "engine/Clipboard.h"
#include "engine/BookScene.h"
#include "engine/Books.h"
#include "engine/CreatedBooks.h"
#include "engine/EditRules.h"
#include "engine/Events.h"
#include "engine/FailSound.h"
#include "engine/FillSession.h"
#include "engine/Flash.h"
#include "engine/InkAndQuill.h"
#include "engine/Storage.h"

#include <set>
#include <utility>

namespace engine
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

        bool Debug() { return Settings::Get().debug; }
    }

    // ------------------------------------------------------------------ book.swf natives

    int BookSession::OnBookOpen(std::u16string_view a_html, bool a_isNote, bool a_booksVanilla, bool a_handwrittenVanilla,
        std::u16string a_booksFace, std::u16string a_handwrittenFace)
    {
        std::scoped_lock lock(_lock);

        const int mode = Settings::Get().fontCopies;
        _export.booksCopies = mode > 0 || (mode < 0 && a_booksVanilla);
        _export.handwrittenCopies = mode > 0 || (mode < 0 && a_handwrittenVanilla);
        _booksFace = a_booksFace.empty() ? u"DBF_Books" : std::move(a_booksFace);
        _handwrittenFace = a_handwrittenFace.empty() ? u"DBF_Handwritten" : std::move(a_handwrittenFace);
        _export.booksFace = _booksFace;
        _export.handwrittenFace = _handwrittenFace;

        const auto* book = RE::BookMenu::GetTargetForm();
        _bookID = book ? book->GetFormID() : 0;

        auto           stored = _bookID != 0 ? Storage::Find(_bookID) : std::nullopt;
        const bool     edited = stored.has_value();
        // a created book has no text of its own (what the menu was given is not its text)
        _original = _bookID != 0 && CreatedBooks::IsCreated(_bookID) ? core::RichText{} : core::ImportHtml(a_html);
        core::RichText doc = edited ? std::move(*stored) : _original;

        if (edited) {
            FixImagePaths(doc);  // the book's own text: the game did it
        }

        // who may change it: a mod's per-book setting, else iLoreBooks for books that came with text
        bool byMod = false;
        _access = Books::AccessFor(_bookID, _original, &byMod);
        _locked = _access == core::Access::kAppend ? core::LockedLength(_original, doc) : 0;

        _model = core::BookModel(std::move(doc), a_isNote);
        _savedText = _model.Text();
        _writing = false;
        _editing = false;
        _editPage = 0;
        _pending.reset();
        _pendingChars.clear();
        _ownTurnEvents = 0;
        _reflowQueued = false;
        _history.Clear();
        _lastAction = Action::kNone;
        _changed = false;
        _temporary = false;
        _goal.reset();
        _navigating = false;
        _open = true;

        const auto images = std::ranges::count(_model.Text(), core::kImage);
        logger::info("Book opened: {:08X} '{}' note={} chars={} styles={} images={}{} - {}{}", _bookID, book ? book->GetName() : "?", a_isNote,
            _model.Text().size(), _model.Doc().styles.size(), images, edited ? " (edited, from save)" : "", core::ToString(_access),
            byMod ? " (set by a mod)" : "");

        if (!a_booksVanilla || !a_handwrittenVanilla || Debug()) {
            logger::info("Book fonts: book font {}, handwriting {} -> bold/italic copies: books={} handwriting={}",
                a_booksVanilla ? "has copies (" + core::ToUtf8(_booksFace) + ")" : std::string("without copies (a font mod: no patch for it)"),
                a_handwrittenVanilla ? "has copies (" + core::ToUtf8(_handwrittenFace) + ")" : std::string("without copies (a font mod: no patch for it)"),
                _export.booksCopies, _export.handwrittenCopies);
        }

        // Pagination needs MeasurePage in AS; we are inside an AS call right now, so defer.
        SKSE::GetTaskInterface()->AddUITask([] { Get().PaginateAll(); });
        const auto id = _bookID;
        SKSE::GetTaskInterface()->AddUITask([id] { Events::Send(DBF_API::Event::kBookOpened, id); });
        return (_export.booksCopies ? 1 : 0) | (_export.handwrittenCopies ? 2 : 0);
    }

    std::u16string BookSession::GetSlotText(std::size_t a_slot)
    {
        std::scoped_lock lock(_lock);
        if (!_open || !_model.IsPaginated()) {
            return {};
        }
        if (auto shown = Addons::SlotText(a_slot)) {
            return std::move(*shown);  // a spare slot showing what an add-on laid on the book (a note)
        }
        const auto page = _model.PageForSlot(a_slot);
        auto       html = page ? core::ExportHtml(_model.Doc(), _model.PageStart(*page), _model.PageEnd(*page), _export) : std::u16string{};
        return html;
    }

    bool BookSession::TurnPage(int a_delta)
    {
        std::scoped_lock lock(_lock);
        if (!_open || _editing) {
            return false;
        }
        const bool ok = _model.TurnPage(a_delta);
        if (ok) {
            Addons::OnPageTurn();  // what lies on the book goes: the turn needs its slot
        }
        if (Debug()) {
            logger::info("TurnPage({}) -> {} left={} set={}", a_delta, ok, _model.LeftPage(), _model.SetIndex());
        }
        if (ok && _pending) {
            SKSE::GetTaskInterface()->AddUITask([] { Get().ResumePending(); });
        }
        return ok;
    }

    void BookSession::PrepForClose()
    {
        std::scoped_lock lock(_lock);
        _model.PrepForClose();
    }

    void BookSession::OnPageOverflow()
    {
        std::scoped_lock lock(_lock);
        if (_noteWriting) {
            _noteHistory.Clear();  // the note was split: undo stays on this side of it
            SKSE::GetTaskInterface()->AddUITask([] { Addons::OnOverflow(); });
            return;
        }
        if (_editing && !_reflowQueued) {
            _reflowQueued = true;
            SKSE::GetTaskInterface()->AddUITask([] { Get().Reflow(); });
        }
    }

    void BookSession::OnEditBoundary(int a_direction)
    {
        if (_noteWriting) {
            return;  // a note is one page: the caret stays on it
        }
        SKSE::GetTaskInterface()->AddUITask([a_direction] { Get().CrossBoundary(a_direction); });
    }

    // ------------------------------------------------------------------ UI side

    // The game's image loader knows a picture by its path in lower case with '\\' (it changes the
    // book's own text that way before showing it): a saved or imported text is brought to the same.
    void BookSession::FixImagePaths(core::RichText& a_doc)
    {
        for (auto& image : a_doc.images) {
            if (core::ToUtf8(image.src).find("://") != 3) {
                continue;  // not img://...: left as it is
            }
            for (auto& c : image.src) {
                c = c == u'/' ? u'\\' : c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 32) : c;
            }
            // the scheme keeps its slashes
            if (image.src.starts_with(u"img:\\\\")) {
                image.src.replace(0, 6, u"img://");
            }
        }
    }

    // The game loads only the pictures named in the book's own text (SendBookText). The ones in a
    // text from the save (pictures added, a created book) are loaded here, for as long as the book is open.
    void BookSession::LoadImages()
    {
        std::set<std::string> loaded;
        const auto&           text = _model.Text();
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] != core::kImage) {
                continue;
            }
            auto src = core::ToUtf8(_model.Doc().ImageAt(i).src);
            if (src.starts_with("img://") && loaded.insert(src).second) {
                Flash::PreloadImage(src);
            }
        }
        if (Debug() && !loaded.empty()) {
            logger::info("Images: {} picture(s) of this book loaded", loaded.size());
        }
    }

    void BookSession::PaginateAll()
    {
        std::scoped_lock lock(_lock);
        auto*            movie = Flash::BookMovie();
        if (!_open || !movie) {
            return;
        }
        LoadImages();  // before measuring: a picture with no size of its own takes the image's
        const auto start = std::chrono::steady_clock::now();
        _model.Paginate(Flash::MakeMeasurer(movie, _export));
        Flash::RefreshSlots(movie);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        logger::info("Paginated: {} pages in {} ms", _model.PageCount(), ms);
    }

    void BookSession::StartWriting(std::optional<std::size_t> a_at)
    {
        std::scoped_lock lock(_lock);
        if (!_open || _writing || !Flash::BookMovie() || !_model.IsPaginated()) {
            CaptureFor(250ms);
            return;
        }
        if (!a_at && Addons::WantsWriting()) {
            // a note lies on the book: writing goes on it (whatever the book's own access)
            if (InkAndQuill::AllowWriting() && Addons::StartWriting()) {
                _writing = true;
                _noteWriting = true;
                _noteHistory.Clear();
                _lastAction = Action::kNone;
                SetTextInput(_textInput, true);
            } else {
                CaptureFor(250ms);
            }
            return;
        }
        if (FillSession::IsActive() || _temporary) {
            CaptureFor(250ms);  // a puzzle page: keys go to its blanks
            return;
        }
        if (_access == core::Access::kReadOnly) {
            logger::info("Writing: this book is read-only");
            if (!a_at) {
                FailSound::Play();  // the key, not a click on the text
            }
            CaptureFor(250ms);
            return;
        }
        if (!InkAndQuill::AllowWriting()) {
            CaptureFor(250ms);
            return;
        }
        _writing = true;
        if (EditRules::Get().AppendOnly()) {
            // hardcore: writing always continues at the end of the book
            const std::size_t last = _model.PageCount() > 0 ? _model.PageCount() - 1 : 0;
            logger::info("Writing started ({}) at the end of the book, page {}", EditRules::Get().Name(), last);
            EditAt(_model.Text().size(), last);
        } else if (a_at) {
            logger::info("Writing started at {} (mouse)", *a_at);
            EditAt(*a_at, std::nullopt);
        } else {
            const std::size_t page = _model.LeftPage();
            const std::size_t at = std::max(_model.PageEnd(page), _locked);  // add only: after the original text
            logger::info("Writing started on page {}{}", page, _locked > 0 ? std::format(" (original text locked up to {})", _locked) : "");
            EditAt(at, at == _model.PageEnd(page) ? std::optional(page) : std::nullopt);
        }
        if (!_editing && !_pending) {
            // could not open the page field: give up cleanly
            _writing = false;
            SetTextInput(_textInput, false);
            CaptureFor(250ms);
            return;
        }
        _goal.reset();
        _navigating = false;
        Events::Send(DBF_API::Event::kWritingStarted, _bookID);
    }

    void BookSession::StopWriting()
    {
        std::scoped_lock lock(_lock);
        if (!_writing) {
            return;
        }
        if (std::exchange(_noteWriting, false)) {
            Addons::StopWriting();
            _writing = false;
            if (auto* movie = Flash::BookMovie()) {
                Flash::SetFocus(movie, false);
            }
            SetTextInput(_textInput, false);
            CaptureFor(300ms);
            return;
        }
        Commit();
        _writing = false;
        _pending.reset();
        _pendingChars.clear();
        if (auto* movie = Flash::BookMovie()) {
            Flash::SetFocus(movie, false);
        }
        SetTextInput(_textInput, false);
        CaptureFor(300ms);  // the Esc that ended writing must not reach the menu
        logger::info("Writing stopped: {} pages", _model.PageCount());
        Events::Send(DBF_API::Event::kWritingStopped, _bookID);
        if (std::exchange(_changed, false)) {
            Events::Send(DBF_API::Event::kBookChanged, _bookID);
        }
    }

    void BookSession::OnMenuClose()
    {
        std::scoped_lock lock(_lock);
        if (!_open) {
            return;
        }
        StopWriting();
        FillSession::OnMenuClose();
        Addons::OnClosingSwing();  // what lies on the book swings away while it closes (dropped when the menu goes)
        SetTextInput(_textInput, false);
        _open = false;
        _goal.reset();
        _navigating = false;
        _captureUntil = 0;
        logger::info("Book closed");
        Events::Send(DBF_API::Event::kBookClosed, _bookID);
    }

    void BookSession::Tick()
    {
        // Several spreads to go (hardcore Enter, a long paste...): the game ignores a turn request
        // while the previous page-turn animation is still playing, so keep asking until we arrive.
        if (_editing || (!_writing && !_navigating)) {
            return;  // cheap exit every frame
        }
        std::scoped_lock lock(_lock);
        if (_pending && _writing && !_editing && Now() >= _nextTurnTry) {
            ResumePending();
        }
        if (_goal) {
            StepToGoal();
        }
    }

    bool BookSession::ConsumeOwnTurnEvent(const RE::BSFixedString& a_event)
    {
        std::scoped_lock lock(_lock);
        const auto*      events = RE::UserEvents::GetSingleton();
        if (_ownTurnEvents <= 0 || !events || (a_event != events->nextPage && a_event != events->prevPage)) {
            return false;
        }
        --_ownTurnEvents;
        return true;
    }

    void BookSession::Reflow()
    {
        std::scoped_lock lock(_lock);
        _reflowQueued = false;
        if (!_editing) {
            return;
        }
        const auto page = _editPage;
        if (const auto pos = Commit()) {
            EditAt(*pos, page);
        }
    }

    void BookSession::CrossBoundary(int a_direction)
    {
        std::scoped_lock lock(_lock);
        if (!_editing) {
            return;
        }
        const std::size_t page = _editPage;
        // Arrow past the first / last page of the book: nothing to move to, keep the field as it is
        // (a held key would otherwise commit and reopen the page on every repeat).
        if ((a_direction == 1 && page + 1 >= _model.PageCount()) || (a_direction == -1 && page == 0)) {
            return;
        }
        const auto pos = Commit();
        if (!pos) {
            return;
        }
        auto* movie = Flash::BookMovie();
        switch (a_direction) {
        case 1:  // caret moved past the end of the page
            if (page + 1 < _model.PageCount()) {
                EditAt(_model.PageStart(page + 1), page + 1);
            } else {
                EditAt(*pos, page);
            }
            break;
        case -1:  // caret moved before the start of the page
            if (page > 0) {
                EditAt(_model.PageEnd(page - 1), page - 1);
            } else {
                EditAt(*pos, page);
            }
            break;
        case -2:  // Backspace at the start of the page: delete the character before it
            if (*pos > _locked) {
                _model.ReplaceRange(*pos - 1, *pos, core::RichText{}, Flash::MakeMeasurer(movie, _export));
                Save();
                Flash::RefreshSlots(movie);
                EditAt(*pos - 1, page > 0 ? std::optional(page - 1) : std::nullopt);
            } else {
                EditAt(*pos, page);
            }
            break;
        case 2:  // Delete at the end of the page: delete the character after it
            if (*pos < _model.Text().size() && *pos >= _locked) {
                _model.ReplaceRange(*pos, *pos + 1, core::RichText{}, Flash::MakeMeasurer(movie, _export));
                Save();
                Flash::RefreshSlots(movie);
            }
            EditAt(*pos, page);
            break;
        default:
            EditAt(*pos, page);
            break;
        }
    }

    std::optional<std::size_t> BookSession::Commit()
    {
        if (!_editing) {
            return std::nullopt;
        }
        auto*      movie = Flash::BookMovie();
        const auto edited = Flash::EndEdit(movie);
        _editing = false;
        if (!edited) {
            logger::warn("Commit: no text returned from book.swf");
            return _model.PageEnd(_editPage);
        }

        bool       exact = false;
        const auto content = core::ImportFlashPage(edited->html, edited->text, core::CharStyle{}, exact);
        if (!exact) {
            logger::warn("Commit: page formatting could not be read back exactly; kept the text without formatting");
            if (Debug()) {
                logger::info("  html: {}", core::ToUtf8(edited->html));
                logger::info("  text: {}", core::ToUtf8(edited->text));
            }
        }
        const auto pageStart = _model.PageStart(_editPage);
        const auto before = _model.PageCount();
        _model.ReplacePage(_editPage, content, Flash::MakeMeasurer(movie, _export));
        Save();
        Flash::RefreshSlots(movie);

        const auto caret = pageStart + core::CodePointsToUnits(content.text, edited->caret);
        if (Debug() || before != _model.PageCount()) {
            logger::info("Committed page {}: pages {} -> {}, caret at {}", _editPage, before, _model.PageCount(), caret);
        }
        return std::min(caret, _model.Text().size());
    }

    void BookSession::EditAt(std::size_t a_position, std::optional<std::size_t> a_preferPage)
    {
        if (!_writing) {
            return;
        }
        const std::size_t page = _model.PageOf(a_position, a_preferPage);
        if (_model.IsVisible(page)) {
            _pending.reset();
            if (!BeginField(page, a_position)) {
                logger::warn("EditAt: could not open page {} for writing", page);
            }
            return;
        }

        // Not on screen: turn the book towards it, continue when the turn arrives (TurnPage).
        _pending = Pending{ a_position, page };
        const auto* events = RE::UserEvents::GetSingleton();
        if (!events) {
            return;
        }
        ++_ownTurnEvents;
        _nextTurnTry = After(150ms);  // retried by Tick until the turn is accepted
        CaptureFor(2000ms);
        RE::BSUIMessageData::SendUIStringMessage(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kUserEvent,
            page > _model.LeftPage() ? events->nextPage : events->prevPage);
        if (Debug()) {
            logger::info("Turning the book towards page {} (caret {})", page, a_position);
        }
    }

    void BookSession::ResumePending()
    {
        std::scoped_lock lock(_lock);
        if (!_writing || _editing || !_pending) {
            return;
        }
        const auto pending = *_pending;
        EditAt(pending.position, pending.preferPage);
    }

    bool BookSession::BeginField(std::size_t a_page, std::size_t a_position)
    {
        auto*      movie = Flash::BookMovie();
        const auto slot = _model.SlotForPage(a_page);
        if (!movie || !slot) {
            return false;
        }
        const auto start = _model.PageStart(a_page);
        const auto end = _model.PageEnd(a_page);
        a_position = std::clamp(a_position, start, end);
        const std::u16string_view text(_model.Text());
        const auto                caret = core::CountCodePoints(text.substr(start, a_position - start));
        const auto                pageChars = core::CountCodePoints(text.substr(start, end - start));

        SetTextInput(_textInput, true);
        Flash::SetFocus(movie, true);
        if (!Flash::BeginEdit(movie, *slot, caret, pageChars)) {
            return false;
        }
        _editPage = a_page;
        _editing = true;
        if (Debug()) {
            logger::info("Editing page {} (slot {}) caret {}", a_page, *slot, caret);
        }

        // replay what was typed while the book was turning
        const auto chars = std::exchange(_pendingChars, {});
        for (const auto c : chars) {
            Flash::SendChar(movie, c);
        }
        return true;
    }

    void BookSession::Save()
    {
        if (_bookID != 0) {
            Storage::Set(_bookID, _model.Doc());
            FollowBookmarks();
            _changed = true;
        }
    }

    void BookSession::FollowBookmarks()
    {
        if (_savedText == _model.Text()) {
            return;
        }
        if (auto marks = Storage::FindBookmarks(_bookID); !marks.empty()) {
            core::FollowEdit(marks, _savedText, _model.Text());
            Storage::SetBookmarks(_bookID, std::move(marks));
        }
        _savedText = _model.Text();
    }

    bool BookSession::ShowDocument(RE::FormID a_book, core::RichText a_doc)
    {
        std::scoped_lock lock(_lock);
        auto*            movie = Flash::BookMovie();
        if (!_open || a_book == 0 || _bookID != a_book || !movie) {
            return false;
        }
        StopWriting();
        _model.SetDocument(std::move(a_doc), Flash::MakeMeasurer(movie, _export));  // not stored
        _temporary = true;
        Flash::RefreshSlots(movie);
        return true;
    }

    bool BookSession::FitsOnePage(const core::RichText& a_doc)
    {
        std::scoped_lock lock(_lock);
        auto*            movie = Flash::BookMovie();
        if (!_open || !movie) {
            return false;
        }
        return Flash::MakeMeasurer(movie, _export)(a_doc, 0, a_doc.Size()) >= a_doc.Size();
    }

    std::optional<std::size_t> BookSession::SlotForSide(int a_side)
    {
        std::scoped_lock lock(_lock);
        if (!_open || !_model.IsPaginated() || a_side < 0 || a_side > 1) {
            return std::nullopt;
        }
        return _model.SlotForPage(_model.LeftPage() + static_cast<std::size_t>(a_side));
    }

    std::optional<std::size_t> BookSession::PageForSlot(std::size_t a_slot)
    {
        std::scoped_lock lock(_lock);
        if (!_open || !_model.IsPaginated() || Addons::SlotText(a_slot)) {
            return std::nullopt;
        }
        return _model.PageForSlot(a_slot);
    }

    bool BookSession::ShowOwnDocument(RE::FormID a_book)
    {
        std::scoped_lock lock(_lock);
        auto*            movie = Flash::BookMovie();
        if (!_open || a_book == 0 || _bookID != a_book || !movie) {
            return false;
        }
        _model.SetDocument(Storage::Find(_bookID).value_or(_original), Flash::MakeMeasurer(movie, _export));
        _temporary = false;
        Flash::RefreshSlots(movie);
        return true;
    }

    bool BookSession::KeepDocument(RE::FormID a_book, core::RichText a_doc)
    {
        {
            std::scoped_lock lock(_lock);
            auto* movie = Flash::BookMovie();
            if (_open && _bookID == a_book && _temporary && movie) {
                // show the book's own text first, so bookmarks follow from it to the kept page
                _model.SetDocument(Storage::Find(_bookID).value_or(_original), Flash::MakeMeasurer(movie, _export));
                _temporary = false;
            }
        }
        if (!ReplaceDocument(a_book, [&](core::RichText& a_current) { a_current = std::move(a_doc); })) {
            Storage::Set(a_book, std::move(a_doc));  // closed: just store it
        }
        return true;
    }

    std::optional<std::size_t> BookSession::CaretPosition()
    {
        std::scoped_lock lock(_lock);
        if (!_writing) {
            return std::nullopt;
        }
        if (_pending) {
            return _pending->position;  // the book is turning to it
        }
        if (!_editing) {
            return std::nullopt;
        }
        // Store the page first: bookmarks count positions in the stored text, and what was typed on
        // this page since the last commit is not in it yet.
        const auto page = _editPage;
        const auto pos = Commit();
        if (pos) {
            EditAt(*pos, page);
        }
        return pos;
    }

    void BookSession::MoveCaretTo(std::size_t a_position)
    {
        std::scoped_lock lock(_lock);
        if (!_writing) {
            return;
        }
        if (_editing) {
            Commit();
        }
        _lastAction = Action::kNone;
        EditAt(std::min(a_position, _model.Text().size()), std::nullopt);
    }

    std::optional<std::size_t> BookSession::PageStartOf(RE::FormID a_book, std::size_t a_page) const
    {
        std::scoped_lock lock(_lock);
        if (!_open || _bookID != a_book || !_model.IsPaginated() || a_page >= _model.PageCount()) {
            return std::nullopt;
        }
        return _model.PageStart(a_page);
    }

    std::optional<std::size_t> BookSession::PageOfPosition(RE::FormID a_book, std::size_t a_position) const
    {
        std::scoped_lock lock(_lock);
        if (!_open || _bookID != a_book || !_model.IsPaginated() || _model.PageCount() == 0) {
            return std::nullopt;
        }
        // a mark at a page start belongs to that page, not to the end of the one before
        const auto pos = std::min(a_position, _model.Text().size());
        for (std::size_t page = 0; page < _model.PageCount(); ++page) {
            if (pos < _model.PageEnd(page) || page + 1 == _model.PageCount() || pos < _model.PageStart(page + 1)) {
                return page;
            }
        }
        return _model.PageCount() - 1;
    }

    // ------------------------------------------------------------------ API

    core::ExportOptions BookSession::PageExportOptions() const
    {
        std::scoped_lock lock(_lock);
        return _export;
    }

    bool BookSession::IsNoteOpen() const
    {
        std::scoped_lock lock(_lock);
        return _open && _model.IsNote();
    }

    RE::FormID BookSession::OpenBook() const
    {
        std::scoped_lock lock(_lock);
        return _open ? _bookID : 0;
    }

    std::optional<std::size_t> BookSession::CurrentPage() const
    {
        std::scoped_lock lock(_lock);
        return _open && _model.IsPaginated() ? std::optional(_model.LeftPage()) : std::nullopt;
    }

    std::optional<std::size_t> BookSession::PageCount() const
    {
        std::scoped_lock lock(_lock);
        return _open && _model.IsPaginated() ? std::optional(_model.PageCount()) : std::nullopt;
    }

    bool BookSession::ReplaceDocument(RE::FormID a_book, const std::function<void(core::RichText&)>& a_change, bool a_store)
    {
        std::scoped_lock lock(_lock);
        if (!_open || a_book == 0 || _bookID != a_book || !_model.IsPaginated()) {
            return false;
        }
        auto* movie = Flash::BookMovie();
        if (!movie) {
            return false;
        }
        StopWriting();  // commits what was typed, so a_change sees it
        core::RichText doc = _model.Doc();
        if (_temporary) {
            // a puzzle page is on screen: the change applies to the book's own text, the puzzle ends
            doc = Storage::Find(_bookID).value_or(_original);
            _temporary = false;
            FillSession::OnDocumentReplaced();
        }
        a_change(doc);
        FixImagePaths(doc);
        _model.SetDocument(std::move(doc), Flash::MakeMeasurer(movie, _export));
        LoadImages();  // drawn after this (RefreshSlots)
        _locked = _access == core::Access::kAppend ? core::LockedLength(_original, _model.Doc()) : 0;
        _history.Clear();
        if (a_store) {
            Storage::Set(_bookID, _model.Doc());  // not Save(): not the player's change
        } else {
            Storage::Erase(_bookID);
        }
        FollowBookmarks();
        Flash::RefreshSlots(movie);
        logger::info("Book {:08X} changed by a mod: {} pages", _bookID, _model.PageCount());
        return true;
    }

    void BookSession::RefreshAccess(RE::FormID a_book)
    {
        std::scoped_lock lock(_lock);
        if (!_open || _bookID != a_book) {
            return;
        }
        _access = Books::AccessFor(_bookID, _original);
        _locked = _access == core::Access::kAppend ? core::LockedLength(_original, _model.Doc()) : 0;
        logger::info("Book {:08X} is now {} (set by a mod)", _bookID, core::ToString(_access));
        if (_access == core::Access::kReadOnly) {
            StopWriting();
        } else if (_writing && _locked > 0) {
            // the caret may be inside text that just became locked: continue after it
            if (const auto pos = Commit()) {
                EditAt(std::max(*pos, _locked), std::nullopt);
            }
        }
    }

    void BookSession::GoToPage(std::size_t a_page)
    {
        std::scoped_lock lock(_lock);
        if (!_open || !_model.IsPaginated() || _model.PageCount() == 0) {
            return;
        }
        StopWriting();
        _goal = std::min(a_page, _model.PageCount() - 1);
        _navigating = true;
        _nextTurnTry = 0;
        StepToGoal();
    }

    void BookSession::StepToGoal()
    {
        if (!_goal || _model.IsVisible(*_goal)) {
            _goal.reset();
            _navigating = false;
            return;
        }
        if (Now() < _nextTurnTry) {
            return;
        }
        const auto* events = RE::UserEvents::GetSingleton();
        if (!events) {
            return;
        }
        ++_ownTurnEvents;
        _nextTurnTry = After(150ms);  // the game ignores turns while one is animating: Tick asks again
        CaptureFor(2000ms);
        RE::BSUIMessageData::SendUIStringMessage(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kUserEvent,
            *_goal > _model.LeftPage() ? events->nextPage : events->prevPage);
    }

    // ------------------------------------------------------------------ mouse

    // The text position a click on a page points at (nullopt: no page there). a_chars: the same
    // position in Flash characters from the page start.
    std::optional<std::size_t> BookSession::ClickPosition(const BookScene::PageHit& a_hit, std::size_t& a_page, std::size_t& a_chars,
        bool a_charUnder, bool a_log)
    {
        if (!_model.IsPaginated() || _model.PageCount() == 0) {
            return std::nullopt;
        }
        a_page = _model.LeftPage() + static_cast<std::size_t>(a_hit.side);
        if (a_page >= _model.PageCount()) {
            if (a_charUnder) {
                return std::nullopt;
            }
            // the empty page after the last one: the end of the book
            a_page = _model.PageCount() - 1;
            const std::u16string_view text(_model.Text());
            a_chars = core::CountCodePoints(text.substr(_model.PageStart(a_page), _model.PageEnd(a_page) - _model.PageStart(a_page)));
            return _model.PageEnd(a_page);
        }
        const auto slot = _model.SlotForPage(a_page);
        if (!slot) {
            return std::nullopt;
        }
        const auto chars = Flash::CharAtPoint(Flash::BookMovie(), *slot, a_hit.fx, a_hit.fy, a_log, a_charUnder);
        if (!chars) {
            return std::nullopt;
        }
        a_chars = *chars;
        // Flash characters (code points) -> UTF-16 position in the book
        const std::u16string_view text(_model.Text());
        const std::size_t         end = _model.PageEnd(a_page);
        std::size_t               pos = _model.PageStart(a_page);
        for (std::size_t n = 0; n < *chars && pos < end; ++n) {
            pos += (text[pos] >= 0xD800 && text[pos] <= 0xDBFF && pos + 1 < end) ? 2 : 1;
        }
        return pos;
    }

    void BookSession::MouseDown(const BookScene::PageHit& a_hit, bool a_doubleClick)
    {
        std::scoped_lock lock(_lock);
        _dragging = false;
        if (!_open || _navigating) {
            return;
        }
        if (Addons::TakesClick()) {
            return;  // a click without Shift sends the note away
        }
        if (Debug()) {
            logger::info("mouse: {} page uv ({:.3f}, {:.3f}) field ({:.3f}, {:.3f}) inText={} double={}", a_hit.side == 0 ? "left" : "right", a_hit.u,
                a_hit.v, a_hit.fx, a_hit.fy, a_hit.inText, a_doubleClick);
        }
        std::size_t page = 0, chars = 0;
        if (FillSession::IsActive()) {
            if (const auto pos = ClickPosition(a_hit, page, chars, true, Debug())) {
                FillSession::ClickAt(*pos);
            }
            return;
        }
        // anywhere on the page counts (the nearest caret): a word at the page's edge stays reachable
        if (_temporary) {
            return;
        }
        const auto pos = ClickPosition(a_hit, page, chars, false, Debug());
        if (!pos) {
            return;
        }
        auto* movie = Flash::BookMovie();
        if (!_writing) {
            StartWriting(*pos);
        } else if (_editing && _editPage == page) {
            if (a_doubleClick) {
                Flash::SelectWord(movie, chars);
            } else {
                Flash::SelectRange(movie, chars, chars);
            }
            _lastAction = Action::kNone;
        } else {
            if (_editing) {
                Commit();
            }
            _lastAction = Action::kNone;
            EditAt(*pos, page);
        }
        _dragging = _writing.load() && !a_doubleClick;
        _dragPage = page;
        _dragAnchor = chars;
    }

    void BookSession::MouseDrag(const BookScene::PageHit& a_hit)
    {
        std::scoped_lock lock(_lock);
        if (!_dragging || !_editing || _editPage != _dragPage) {
            return;
        }
        std::size_t page = 0, chars = 0;
        if (!ClickPosition(a_hit, page, chars) || page != _dragPage) {
            return;
        }
        Flash::SelectRange(Flash::BookMovie(), _dragAnchor, chars);
    }

    void BookSession::MouseUp()
    {
        std::scoped_lock lock(_lock);
        _dragging = false;
    }

    // ------------------------------------------------------------------ keyboard

    void BookSession::TypeChar(std::uint32_t a_char)
    {
        std::scoped_lock lock(_lock);
        if (_noteWriting) {
            const bool space = a_char == u' ';  // undo steps: one per word, as in the book
            if (_lastAction != Action::kTyping || (_lastCharWasSpace && !space)) {
                NoteCheckpoint();
            }
            _lastAction = Action::kTyping;
            _lastCharWasSpace = space;
            Flash::SendChar(Flash::BookMovie(), a_char);
            return;
        }
        if (_editing && EditRules::Get().AppendOnly() && !AtInkEnd()) {
            _pendingChars.push_back(a_char);  // typed after the move to the end of the book
            MoveToInkEnd();
            return;
        }
        if (_editing && InLockedText(false)) {
            _pendingChars.push_back(a_char);  // typed after the move past the original text
            MoveTo(_locked);
            return;
        }
        if (_editing) {
            // undo steps: one per word (a checkpoint before the first letter after a space)
            const bool space = a_char == u' ';
            if (_lastAction != Action::kTyping || (_lastCharWasSpace && !space)) {
                Checkpoint();
            }
            _lastAction = Action::kTyping;
            _lastCharWasSpace = space;
            Flash::SendChar(Flash::BookMovie(), a_char);
        } else if (_writing) {
            _pendingChars.push_back(a_char);
            ResumePending();
        }
    }

    void BookSession::EditKey(RE::GFxKey::Code a_key, bool a_shift)
    {
        std::scoped_lock lock(_lock);
        if (_noteWriting) {
            const bool deleting = a_key == RE::GFxKey::kBackspace || a_key == RE::GFxKey::kDelete;
            if (deleting && _lastAction != Action::kDeleting) {
                NoteCheckpoint();
            }
            _lastAction = deleting ? Action::kDeleting : Action::kNone;
            Flash::EditKey(Flash::BookMovie(), a_key, a_shift);
            return;
        }
        if (_editing) {
            const bool deleting = a_key == RE::GFxKey::kBackspace || a_key == RE::GFxKey::kDelete;
            if (deleting && !EditRules::Get().CanDelete()) {
                if (Debug()) {
                    logger::info("{} writing: deleting is not allowed", EditRules::Get().Name());
                }
                FailSound::Play();
                return;
            }
            if (deleting && InLockedText(a_key == RE::GFxKey::kBackspace)) {
                if (Debug()) {
                    logger::info("Add-only book: the original text cannot be deleted");
                }
                FailSound::Play();
                return;
            }
            if (deleting) {
                if (_lastAction != Action::kDeleting) {
                    Checkpoint();
                }
                _lastAction = Action::kDeleting;
            } else {
                _lastAction = Action::kNone;  // moving the caret ends a typing / deleting run
            }
            Flash::EditKey(Flash::BookMovie(), a_key, a_shift);
        } else if (_writing) {
            ResumePending();
        }
    }

    // Enter in our own text, as Paste does it: a selection is replaced, the paragraph's alignment kept
    void BookSession::NewParagraphInText()
    {
        Checkpoint();
        _lastAction = Action::kNone;
        const std::size_t page = _editPage;
        auto*             movie = Flash::BookMovie();
        const auto        selection = EditSelection();  // before Commit; the page's start does not move
        const auto        caret = Commit();
        if (!caret) {
            return;
        }
        const auto  size = _model.Text().size();
        std::size_t from = *caret, to = *caret;
        if (selection && selection->begin != selection->end) {
            from = std::min(selection->begin, size);
            to = std::min(selection->end, size);
        }
        from = std::max(from, _locked);
        to = std::max(to, from);
        const auto     align = _model.Doc().ParagraphAlignAt(from);
        core::RichText line;
        line.AppendTerminator(core::kParagraph, align);
        line.tailAlign = align;
        _model.ReplaceRange(from, to, line, Flash::MakeMeasurer(movie, _export));
        Save();
        Flash::RefreshSlots(movie);
        if (Debug()) {
            logger::info("New line at {} (a book with a picture)", from);
        }
        EditAt(from + line.Size(), page);
    }

    void BookSession::NewParagraph()
    {
        std::scoped_lock lock(_lock);
        if (_noteWriting) {
            NoteCheckpoint();
            _lastAction = Action::kNone;
            Flash::InsertParagraph(Flash::BookMovie());
            return;
        }
        if (_editing && EditRules::Get().AppendOnly() && !AtInkEnd()) {
            MoveToInkEnd();
            if (!_editing) {
                return;  // the book is turning to the end; press Enter again there
            }
        }
        if (_editing && InLockedText(false)) {
            MoveTo(_locked);
            if (!_editing) {
                return;  // turning to the end of the original text; press Enter again there
            }
        }
        if (_editing) {
            // a book with a picture: the game crashed in TextField.replaceSel (AE 85513: the field's default
            // format, put on the new line, had a broken font name; 2026-12-26), so the new line is made in our
            // text and the page shown again, as a picture or a paste is put in
            if (_model.Text().find(core::kImage) != std::u16string::npos) {
                NewParagraphInText();
                return;
            }
            Checkpoint();
            _lastAction = Action::kNone;
            Flash::InsertParagraph(Flash::BookMovie());
        } else if (_writing) {
            ResumePending();
        }
    }

    void BookSession::SelectAll()
    {
        std::scoped_lock lock(_lock);
        if (_editing || _noteWriting) {
            _lastAction = Action::kNone;
            Flash::SelectAll(Flash::BookMovie());
        }
    }

    void BookSession::Copy()
    {
        std::scoped_lock lock(_lock);
        if (_noteWriting) {
            const auto note = NoteSnapshot();
            if (!note || note->selectionBegin == note->selectionEnd) {
                return;
            }
            _clipboard = note->doc.Slice(note->selectionBegin, note->selectionEnd);
        } else {
            if (!_editing) {
                return;
            }
            const auto state = Snapshot();
            if (!state || state->selectionBegin == state->selectionEnd) {
                return;
            }
            _clipboard = state->doc.Slice(state->selectionBegin, state->selectionEnd);
        }
        _clipboardPlain = core::ToClipboardText(_clipboard);
        if (!Clipboard::SetText(_clipboardPlain)) {
            logger::warn("Copy: could not write the Windows clipboard (kept for pasting in books)");
        }
        if (Debug()) {
            logger::info("Copied {} characters", _clipboard.Size());
        }
    }

    void BookSession::Cut()
    {
        std::scoped_lock lock(_lock);
        if (_noteWriting) {
            Copy();
            if (_clipboard.Empty()) {
                return;
            }
            NoteCheckpoint();
            _lastAction = Action::kNone;
            Flash::EditKey(Flash::BookMovie(), RE::GFxKey::kDelete, false);  // deletes the selection
            return;
        }
        if (!_editing) {
            return;
        }
        Copy();
        if (_clipboard.Empty()) {
            return;
        }
        if (!EditRules::Get().CanDelete() || InLockedText(false)) {
            FailSound::Play();
            return;  // hardcore / original text: cutting is copying
        }
        Checkpoint();
        _lastAction = Action::kNone;
        Flash::EditKey(Flash::BookMovie(), RE::GFxKey::kDelete, false);  // deletes the selection
    }

    void BookSession::Paste()
    {
        std::scoped_lock lock(_lock);
        if (_noteWriting) {
            // the Windows clipboard's text (what we copied is on it too), in place of the selection; a
            // note too full for it continues on a new one (OnPageOverflow)
            auto text = Clipboard::GetText().value_or(_clipboardPlain);
            if (text.empty()) {
                return;
            }
            for (std::size_t at = 0; (at = text.find(u'\n', at)) != std::u16string::npos;) {  // Flash's paragraph break is "\r"
                if (at > 0 && text[at - 1] == u'\r') {
                    text.erase(at, 1);
                } else {
                    text[at++] = u'\r';
                }
            }
            NoteCheckpoint();
            _lastAction = Action::kNone;
            Flash::InsertText(Flash::BookMovie(), text);
            return;
        }
        if (!_editing) {
            return;
        }
        const auto system = Clipboard::GetText();
        if (!system && _clipboard.Empty()) {
            return;
        }
        Checkpoint();
        _lastAction = Action::kNone;

        const std::size_t page = _editPage;
        auto*             movie = Flash::BookMovie();
        const auto        edited = Flash::PeekEdit(movie);
        const auto        caret = Commit();
        if (!caret) {
            return;
        }
        // selection in document positions (Commit replaced the page; its start did not move)
        std::size_t from = *caret, to = *caret;
        if (EditRules::Get().AppendOnly()) {
            from = to = _model.Text().size();  // hardcore: pasted text goes to the end of the book
        } else if (edited && edited->selectionBegin != edited->selectionEnd) {
            const auto start = _model.PageStart(page);
            bool       exact = false;
            const auto content = core::ImportFlashPage(edited->html, edited->text, core::CharStyle{}, exact);
            from = start + core::CodePointsToUnits(content.text, edited->selectionBegin);
            to = start + core::CodePointsToUnits(content.text, edited->selectionEnd);
        }
        if (from < _locked) {  // add only: never into or over the original text
            to = std::max(to, _locked);
            from = _locked;
        }

        // our own copy keeps formatting; text from other programs takes the style at the caret
        core::RichText insert;
        if (!_clipboard.Empty() && (!system || core::NormalizeNewlines(*system) == core::NormalizeNewlines(_clipboardPlain))) {
            insert = _clipboard;
        } else {
            const auto& doc = _model.Doc();
            const auto  style = from > 0 && !core::IsTerminator(doc.text[from - 1]) && doc.text[from - 1] != core::kImage ?
                                    doc.StyleAt(from - 1) :
                                    core::CharStyle{};
            insert = core::FromClipboardText(*system, style, doc.ParagraphAlignAt(from));
        }

        _model.ReplaceRange(from, to, insert, Flash::MakeMeasurer(movie, _export));
        Save();
        Flash::RefreshSlots(movie);
        if (Debug()) {
            logger::info("Pasted {} characters at {}", insert.Size(), from);
        }
        EditAt(from + insert.Size(), EditRules::Get().AppendOnly() ? std::optional(_model.PageCount() - 1) : std::optional(page));
    }

    void BookSession::Undo()
    {
        std::scoped_lock lock(_lock);
        if (_noteWriting) {
            auto current = NoteSnapshot();
            if (!current) {
                return;
            }
            if (auto entry = _noteHistory.Undo({ std::move(current->doc), current->caret })) {
                _lastAction = Action::kNone;
                Addons::RestoreDraft(entry->doc, entry->caret);
            }
            return;
        }
        if (!_writing) {
            return;
        }
        if (!EditRules::Get().CanUndo()) {
            if (Debug()) {
                logger::info("{} writing: no undo (load an earlier save)", EditRules::Get().Name());
            }
            FailSound::Play();
            return;
        }
        auto current = Snapshot();
        if (!current) {
            return;
        }
        if (auto entry = _history.Undo({ std::move(current->doc), current->caret })) {
            Restore(*entry);
            logger::info("Undo ({} steps left)", _history.UndoSteps());
        } else if (Debug()) {
            logger::info("Undo: nothing to undo");
        }
    }

    void BookSession::Redo()
    {
        std::scoped_lock lock(_lock);
        if (_noteWriting) {
            auto current = NoteSnapshot();
            if (!current) {
                return;
            }
            if (auto entry = _noteHistory.Redo({ std::move(current->doc), current->caret })) {
                _lastAction = Action::kNone;
                Addons::RestoreDraft(entry->doc, entry->caret);
            }
            return;
        }
        if (!_writing) {
            return;
        }
        if (!EditRules::Get().CanUndo()) {
            if (Debug()) {
                logger::info("{} writing: no undo (load an earlier save)", EditRules::Get().Name());
            }
            FailSound::Play();
            return;
        }
        auto current = Snapshot();
        if (!current) {
            return;
        }
        if (auto entry = _history.Redo({ std::move(current->doc), current->caret })) {
            Restore(*entry);
            logger::info("Redo");
        } else if (Debug()) {
            logger::info("Redo: nothing to redo");
        }
    }

    void BookSession::Command(EditCommand a_command)
    {
        if (_noteWriting && (a_command == EditCommand::kToggleBookmark || a_command == EditCommand::kNextBookmark)) {
            return;  // bookmarks are the book's
        }
        switch (a_command) {
        case EditCommand::kSelectAll: SelectAll(); break;
        case EditCommand::kCopy: Copy(); break;
        case EditCommand::kCut: Cut(); break;
        case EditCommand::kPaste: Paste(); break;
        case EditCommand::kUndo: Undo(); break;
        case EditCommand::kRedo: Redo(); break;
        case EditCommand::kBold:
        case EditCommand::kItalic:
        case EditCommand::kUnderline:
        case EditCommand::kScratch:
        case EditCommand::kBlackout: ToggleFormat(a_command); break;
        case EditCommand::kToggleBookmark: Books::ToggleBookmarkHere(); break;
        case EditCommand::kNextBookmark: Books::GoToNextBookmark(); break;
        default: break;
        }
    }

    void BookSession::ToggleFormat(EditCommand a_format)
    {
        std::scoped_lock lock(_lock);
        if (!_editing && !_noteWriting) {
            return;
        }
        const char* kind = a_format == EditCommand::kBold      ? "bold" :
                           a_format == EditCommand::kItalic    ? "italic" :
                           a_format == EditCommand::kUnderline ? "underline" :
                           a_format == EditCommand::kScratch   ? "cross" :
                           a_format == EditCommand::kBlackout  ? "black" :
                                                                 nullptr;
        if (!kind) {
            return;
        }
        if (_noteWriting) {
            NoteCheckpoint();
        } else {
            Checkpoint();
        }
        _lastAction = Action::kNone;
        Flash::ToggleFormat(Flash::BookMovie(), kind);
    }

    bool BookSession::ApplyFormat(std::string_view a_kind, std::string_view a_value)
    {
        std::scoped_lock lock(_lock);
        if (!_editing && !_noteWriting) {
            logger::info("Format {}={} from an add-on: not writing", a_kind, a_value);
            return false;
        }
        if (_noteWriting) {
            NoteCheckpoint();
        } else {
            Checkpoint();
        }
        _lastAction = Action::kNone;
        const std::string kind(a_kind);
        const std::string value(a_value);
        const bool ok = Flash::SetFormat(Flash::BookMovie(), kind.c_str(), value.c_str());
        logger::info("Format {}={} from an add-on: {}", kind, value, ok ? "applied" : "book.swf refused it");
        return ok;
    }

    bool BookSession::InsertAtCaret(const core::RichText& a_fragment)
    {
        std::scoped_lock lock(_lock);
        if (!_editing || a_fragment.Empty()) {
            logger::info("Insert from an add-on: {}", _editing ? "nothing to insert" : "not writing on a page of the book");
            return false;
        }
        Checkpoint();
        _lastAction = Action::kNone;
        const std::size_t page = _editPage;
        auto*             movie = Flash::BookMovie();
        const auto        caret = Commit();
        if (!caret) {
            logger::warn("Insert from an add-on: the page could not be read back");
            return false;
        }
        std::size_t at = *caret;
        if (EditRules::Get().AppendOnly()) {
            at = _model.Text().size();  // hardcore: only at the end of the book
        }
        at = std::max(at, _locked);  // add only: never into the original text
        _model.ReplaceRange(at, at, a_fragment, Flash::MakeMeasurer(movie, _export));
        Save();
        Flash::RefreshSlots(movie);
        const bool pageBreak = a_fragment.text.find(core::kPageBreak) != std::u16string::npos;
        logger::info("Inserted {} characters from an add-on at {}{}; {} pages", a_fragment.Size(), at, pageBreak ? " (page break)" : "",
            _model.PageCount());
        EditAt(at + a_fragment.Size(), pageBreak ? std::nullopt : std::optional(page));
        return true;
    }

    bool BookSession::AtInkEnd()
    {
        if (!_editing || _editPage + 1 != _model.PageCount()) {
            return false;
        }
        const auto edited = Flash::PeekEdit(Flash::BookMovie());
        return edited && edited->caret == edited->text.size() && edited->selectionBegin == edited->selectionEnd;
    }

    void BookSession::MoveToInkEnd()
    {
        Commit();
        EditAt(_model.Text().size(), _model.PageCount() > 0 ? std::optional(_model.PageCount() - 1) : std::nullopt);
    }

    std::optional<BookSession::Selection> BookSession::EditSelection()
    {
        const auto edited = _editing ? Flash::PeekEdit(Flash::BookMovie()) : std::nullopt;
        if (!edited) {
            return std::nullopt;
        }
        // Flash counts every character as one (paragraph '\r', image ' '), like the model
        const auto start = _model.PageStart(_editPage);
        const auto at = [&](std::size_t a_chars) { return start + core::CodePointsToUnits(edited->text, a_chars); };
        return Selection{ at(edited->caret), at(std::min(edited->selectionBegin, edited->selectionEnd)),
            at(std::max(edited->selectionBegin, edited->selectionEnd)) };
    }

    bool BookSession::InLockedText(bool a_backspace)
    {
        if (_locked == 0 || !_editing || _model.PageStart(_editPage) >= _locked) {
            return false;  // cheap: nothing locked on this page
        }
        const auto sel = EditSelection();
        if (!sel) {
            return true;  // cannot tell: be safe
        }
        if (sel->begin != sel->end) {
            return sel->begin < _locked;  // the selection would be replaced / deleted
        }
        return a_backspace ? sel->caret <= _locked : sel->caret < _locked;
    }

    void BookSession::MoveTo(std::size_t a_position)
    {
        const auto page = _editPage;
        Commit();
        a_position = std::min(a_position, _model.Text().size());
        EditAt(a_position, _model.PageOf(a_position, page) == page ? std::optional(page) : std::nullopt);
    }

    std::optional<BookSession::State> BookSession::Snapshot()
    {
        State state{ _model.Doc(), _pending ? _pending->position : _model.PageEnd(_model.LeftPage()), 0, 0 };
        if (!_editing) {
            state.selectionBegin = state.selectionEnd = state.caret;
            return state;
        }
        const auto edited = Flash::PeekEdit(Flash::BookMovie());
        if (!edited) {
            return std::nullopt;
        }
        bool       exact = false;
        const auto content = core::ImportFlashPage(edited->html, edited->text, core::CharStyle{}, exact);
        const auto start = _model.PageStart(_editPage);
        state.doc.Replace(start, _model.PageEnd(_editPage), content);
        state.caret = start + core::CodePointsToUnits(content.text, edited->caret);
        state.selectionBegin = start + core::CodePointsToUnits(content.text, edited->selectionBegin);
        state.selectionEnd = start + core::CodePointsToUnits(content.text, edited->selectionEnd);
        return state;
    }

    std::optional<BookSession::NoteState> BookSession::NoteSnapshot()
    {
        const auto edited = Flash::PeekEdit(Flash::BookMovie());
        if (!edited) {
            return std::nullopt;
        }
        bool      exact = false;
        NoteState state{ core::ImportFlashPage(edited->html, edited->text, core::CharStyle{}, exact), edited->caret, 0, 0 };
        const auto from = std::min(edited->selectionBegin, edited->selectionEnd);
        const auto to = std::max(edited->selectionBegin, edited->selectionEnd);
        state.selectionBegin = core::CodePointsToUnits(state.doc.text, from);
        state.selectionEnd = core::CodePointsToUnits(state.doc.text, to);
        return state;
    }

    void BookSession::NoteCheckpoint()
    {
        if (auto state = NoteSnapshot()) {
            _noteHistory.Push({ std::move(state->doc), state->caret });
        }
    }

    void BookSession::Checkpoint()
    {
        if (auto state = Snapshot()) {
            _history.Push({ std::move(state->doc), state->caret });
        }
    }

    void BookSession::Restore(const core::HistoryEntry& a_entry)
    {
        auto* movie = Flash::BookMovie();
        if (_editing) {
            Flash::EndEdit(movie);  // the current page is already in the redo/undo entry
            _editing = false;
        }
        _pending.reset();
        _lastAction = Action::kNone;
        _model.SetDocument(a_entry.doc, Flash::MakeMeasurer(movie, _export));
        Save();
        Flash::RefreshSlots(movie);
        EditAt(std::min(a_entry.caret, _model.Text().size()), std::nullopt);
    }

    // ------------------------------------------------------------------ input side

    bool BookSession::IsCapturingInput() const
    {
        return _writing.load() || Now() < _captureUntil.load();
    }

    void BookSession::CaptureFor(std::chrono::milliseconds a_grace)
    {
        _captureUntil = After(a_grace);
    }

    void BookSession::RequestStartWriting()
    {
        if (!_open || _writing) {
            return;
        }
        CaptureFor(1000ms);  // swallow the menu's reaction to this key until writing starts
        SKSE::GetTaskInterface()->AddUITask([] { Get().StartWriting(); });
    }

    void BookSession::RequestStopWriting()
    {
        if (!_writing) {
            return;
        }
        CaptureFor(1000ms);
        SKSE::GetTaskInterface()->AddUITask([] { Get().StopWriting(); });
    }
}
