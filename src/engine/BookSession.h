#pragma once

// State of the currently open book: the model, the writing state, and the glue between
// book.swf (Scaleform natives), the Book Menu hook and the edit input sink.
//
// Writing (Enter ... Esc) is one continuous session over the whole book. Underneath, one page at
// a time is an input field in book.swf. The caret is tracked as a position in the whole document,
// so after a reflow or a page turn editing resumes in the right place:
//   - text pushed past the bottom of a page  -> commit, reflow, continue where the caret went
//   - arrow / backspace / delete past a page edge -> commit, continue on the neighbouring page
//   - caret lands on a page that is not on screen -> the book turns (vanilla page-turn event),
//     editing resumes when the turn arrives
//
// Threading: everything runs on the game's main thread (UI tasks, menu messages, Scaleform
// natives, input dispatch). The mutex is recursive because C++ -> AS -> C++ re-enters
// (RefreshSlots -> GetSlotText). Natives never Invoke AS; they queue UI tasks.

#include "Settings.h"
#include "core/Access.h"
#include "core/BookModel.h"
#include "core/History.h"
#include "core/Html.h"

namespace engine
{
    class BookSession
    {
    public:
        static BookSession& Get()
        {
            static BookSession instance;
            return instance;
        }

        // --- called from book.swf (Scaleform natives; must not Invoke AS) ---------------
        // a_*Vanilla: book.swf found the vanilla font active (no font mod). Returns which bold/italic
        // font copies to use (bit 1 books, bit 2 handwritten).
        int            OnBookOpen(std::u16string_view a_html, bool a_isNote, bool a_booksVanilla, bool a_handwrittenVanilla);
        std::u16string GetSlotText(std::size_t a_slot);
        bool           TurnPage(int a_delta);
        void           PrepForClose();
        void           OnPageOverflow();               // the edit field holds more than one page
        void           OnEditBoundary(int a_direction);  // +-1 caret left the page, +-2 delete across the edge

        // --- called from the menu hook / UI tasks (may Invoke AS) --------------------------
        void StartWriting();  // Enter
        void StopWriting();   // Esc / menu closing
        void OnMenuClose();
        void Tick();  // every frame while the book is open
        // The hook lets through the page-turn events we send ourselves.
        bool ConsumeOwnTurnEvent(const RE::BSFixedString& a_event);

        // Keyboard input while writing (UI tasks queued by EditInput).
        void TypeChar(std::uint32_t a_char);
        void EditKey(RE::GFxKey::Code a_key, bool a_shift);
        void NewParagraph();
        void Command(EditCommand a_command);  // shortcuts (configurable)
        void SelectAll();
        void Copy();
        void Cut();
        void Paste();
        void Undo();
        void Redo();
        void ToggleFormat(EditCommand a_format);  // kBold / kItalic / kUnderline / kScratch / kBlackout

        // --- API (engine/Books, api/) ------------------------------------------------------------
        [[nodiscard]] RE::FormID                 OpenBook() const;  // any thread; 0 = none
        [[nodiscard]] std::optional<std::size_t> CurrentPage() const;
        [[nodiscard]] std::optional<std::size_t> PageCount() const;
        // Main thread. Changes the open book's text (stops writing first). false: a_book is not open.
        bool ReplaceDocument(RE::FormID a_book, const std::function<void(core::RichText&)>& a_change, bool a_store = true);
        void RefreshAccess(RE::FormID a_book);  // main thread, after a mod changed the book's access
        void GoToPage(std::size_t a_page);      // main thread: turn there with the vanilla animation
        // Any thread; nullopt when no book is open (or a_book is not the open one).
        [[nodiscard]] std::optional<std::size_t> PageStartOf(RE::FormID a_book, std::size_t a_page) const;
        [[nodiscard]] std::optional<std::size_t> PageOfPosition(RE::FormID a_book, std::size_t a_position) const;
        // Main thread, while writing: the cursor as a position in the book (stores the open page first,
        // so the position matches the stored text); move the cursor there (turns pages).
        [[nodiscard]] std::optional<std::size_t> CaretPosition();
        void                                     MoveCaretTo(std::size_t a_position);

        // --- called from the input sink ----------------------------------------------------
        // True while writing and for a short grace period after it: the Book Menu must not
        // see keys or user events (Enter would take the book, Esc would close it).
        [[nodiscard]] bool IsCapturingInput() const;
        [[nodiscard]] bool IsWriting() const { return _writing.load(); }
        [[nodiscard]] bool IsOpen() const { return _open.load(); }
        void               RequestStartWriting();  // input thread -> UI task
        void               RequestStopWriting();

    private:
        struct Pending
        {
            std::size_t                position;
            std::optional<std::size_t> preferPage;
        };

        BookSession() = default;

        void PaginateAll();  // UI task
        void Reflow();       // UI task after OnPageOverflow
        void CrossBoundary(int a_direction);

        // Ends the field edit and writes the page into the model. Returns the caret position in the document.
        std::optional<std::size_t> Commit();
        // Continues writing at a document position: edits the page if it is on screen, else turns the book.
        void EditAt(std::size_t a_position, std::optional<std::size_t> a_preferPage);
        void ResumePending();
        bool BeginField(std::size_t a_page, std::size_t a_position);

        // Undo support: the document as it is right now (the open page read from Flash without ending the edit).
        struct State
        {
            core::RichText doc;
            std::size_t    caret{ 0 };
            std::size_t    selectionBegin{ 0 };
            std::size_t    selectionEnd{ 0 };
        };
        std::optional<State> Snapshot();
        enum class Action
        {
            kNone,
            kTyping,
            kDeleting
        };
        void Checkpoint();
        // Append-only rules (hardcore): true if the caret is at the end of the book with nothing selected.
        bool AtInkEnd();
        void MoveToInkEnd();
        // Add-only books (iLoreBooks = 1): the original text [0, _locked) cannot change.
        // Caret / selection of the open page in document positions.
        struct Selection
        {
            std::size_t caret, begin, end;
        };
        std::optional<Selection> EditSelection();
        bool                     InLockedText(bool a_backspace);  // would typing / deleting here touch the original?
        void                     MoveTo(std::size_t a_position);
        void Restore(const core::HistoryEntry& a_entry);
        void Save();
        void FollowBookmarks();  // bookmarks move with the text changed since _savedText
        void StepToGoal();  // GoToPage: one turn towards _goal
        void CaptureFor(std::chrono::milliseconds a_grace);

        mutable std::recursive_mutex _lock;
        std::atomic<bool>            _open{ false };
        std::atomic<bool>            _writing{ false };  // Enter ... Esc
        std::atomic<bool>            _editing{ false };  // a page field is active right now
        std::atomic<std::int64_t>    _captureUntil{ 0 };  // steady_clock ticks

        core::BookModel            _model;
        core::ExportOptions        _export;  // bold/italic font copies (font mods)
        core::RichText             _original;  // the text the book came with
        std::u16string             _savedText;  // the text as last stored (bookmarks follow changes from it)
        core::Access               _access{ core::Access::kFull };
        bool                       _changed{ false };  // the player changed the book this writing session
        std::optional<std::size_t> _goal;              // GoToPage target
        std::atomic<bool>          _navigating{ false };
        std::size_t                _locked{ 0 };  // add-only: length of the original text
        RE::FormID                 _bookID{ 0 };
        std::size_t                _editPage{ 0 };
        std::optional<Pending>     _pending;          // waiting for a page turn
        std::vector<std::uint32_t> _pendingChars;     // typed while the book was turning
        int                        _ownTurnEvents{ 0 };
        std::int64_t               _nextTurnTry{ 0 };  // steady_clock ticks: when to ask for the next turn
        bool                       _reflowQueued{ false };
        core::History              _history;
        Action                     _lastAction{ Action::kNone };
        bool                       _lastCharWasSpace{ false };
        core::RichText             _clipboard;       // last copy, with formatting
        std::u16string             _clipboardPlain;  // what we put on the Windows clipboard for it
        bool                       _textInput{ false };  // ControlMap::AllowTextInput(true) is active
    };
}
