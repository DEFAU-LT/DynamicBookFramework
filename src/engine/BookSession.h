#pragma once

#include "engine/BookScene.h"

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
        // a_booksFace / a_handwrittenFace: the copies book.swf found matching (empty: DBF_Books / DBF_Handwritten)
        int            OnBookOpen(std::u16string_view a_html, bool a_isNote, bool a_booksVanilla, bool a_handwrittenVanilla,
                       std::u16string a_booksFace = {}, std::u16string a_handwrittenFace = {});
        std::u16string GetSlotText(std::size_t a_slot);
        bool           TurnPage(int a_delta);
        void           PrepForClose();
        void           OnPageOverflow();               // the edit field holds more than one page
        void           OnEditBoundary(int a_direction);  // +-1 caret left the page, +-2 delete across the edge

        // --- called from the menu hook / UI tasks (may Invoke AS) --------------------------
        void StartWriting(std::optional<std::size_t> a_at = std::nullopt);  // Enter (a_at: a mouse click)
        void StopWriting();   // Esc / menu closing
        void OnMenuClose();

        // mouse (main thread): a press on a page, dragging with the button held, the release
        void MouseDown(const BookScene::PageHit& a_hit, bool a_doubleClick);
        void MouseDrag(const BookScene::PageHit& a_hit);
        void MouseUp();
        void Tick();  // every frame while the book is open
        // The hook lets through the page-turn events we send ourselves.
        bool ConsumeOwnTurnEvent(const RE::BSFixedString& a_event);

        // Keyboard input while writing (UI tasks queued by EditInput).
        void TypeChar(std::uint32_t a_char);
        void EditKey(RE::GFxKey::Code a_key, bool a_shift);
        void NewParagraph();
        void NewParagraphInText();  // Enter in a book with a picture (Flash's own way crashed)
        void Command(EditCommand a_command);  // shortcuts (configurable)
        void SelectAll();
        void Copy();
        void Cut();
        void Paste();
        void Undo();
        void Redo();
        void ToggleFormat(EditCommand a_format);  // kBold / kItalic / kUnderline / kScratch / kBlackout
        // API v9 (add-ons with a format bar): "font" "size" "color" "align" on the selection or the typing format
        bool ApplyFormat(std::string_view a_kind, std::string_view a_value);
        // API v9: a fragment (text, images, a page break) put in at the caret while writing
        bool InsertAtCaret(const core::RichText& a_fragment);

        // --- API (engine/Books, api/) ------------------------------------------------------------
        [[nodiscard]] RE::FormID                 OpenBook() const;  // any thread; 0 = none
        [[nodiscard]] std::optional<std::size_t> CurrentPage() const;
        [[nodiscard]] std::optional<std::size_t> PageCount() const;
        // Main thread. Changes the open book's text (stops writing first). false: a_book is not open.
        bool ReplaceDocument(RE::FormID a_book, const std::function<void(core::RichText&)>& a_change, bool a_store = true);
        void RefreshAccess(RE::FormID a_book);  // main thread, after a mod changed the book's access
        void GoToPage(std::size_t a_page);      // main thread: turn there with the vanilla animation
        // Main thread. A page shown on the open book without being saved (fill-in puzzles), the
        // book's own text shown again, or a page kept as the book's stored text.
        bool ShowDocument(RE::FormID a_book, core::RichText a_doc);
        bool ShowOwnDocument(RE::FormID a_book);
        bool KeepDocument(RE::FormID a_book, core::RichText a_doc);
        // Main thread: a_doc fits on one page of the open book (fill-in centring).
        [[nodiscard]] bool FitsOnePage(const core::RichText& a_doc);
        // Main thread: the Flash slot showing a page of the spread (0 left / the note, 1 right).
        [[nodiscard]] std::optional<std::size_t> SlotForSide(int a_side);
        [[nodiscard]] std::optional<std::size_t> PageForSlot(std::size_t a_slot);  // the book page a slot shows (none: empty, or an add-on's)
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
        [[nodiscard]] bool IsNoteOpen() const;  // the open item is a note (one page)
        [[nodiscard]] core::ExportOptions PageExportOptions() const;  // how pages are written for Flash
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
        void LoadImages();   // UI task: the pictures of the text on screen, for the game's image loader
        static void FixImagePaths(core::RichText& a_doc);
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
        // The note laid on the book being written on (BookNotes): its own undo steps; caret in Flash
        // characters, selection in its text's units.
        struct NoteState
        {
            core::RichText doc;
            std::size_t    caret{ 0 };
            std::size_t    selectionBegin{ 0 };
            std::size_t    selectionEnd{ 0 };
        };
        std::optional<NoteState> NoteSnapshot();
        void                     NoteCheckpoint();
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
        void StepToGoal();
        std::optional<std::size_t> ClickPosition(const BookScene::PageHit& a_hit, std::size_t& a_page, std::size_t& a_chars,
            bool a_charUnder = false, bool a_log = false);  // GoToPage: one turn towards _goal
        void CaptureFor(std::chrono::milliseconds a_grace);

        mutable std::recursive_mutex _lock;
        std::atomic<bool>            _open{ false };
        std::atomic<bool>            _writing{ false };  // Enter ... Esc
        std::atomic<bool>            _editing{ false };  // a page field is active right now
        std::atomic<std::int64_t>    _captureUntil{ 0 };  // steady_clock ticks

        core::BookModel            _model;
        core::ExportOptions        _export;  // bold/italic font copies (font mods)
        std::u16string             _booksFace;  // the copies in use (_export points at these)
        std::u16string             _handwrittenFace;
        core::RichText             _original;  // the text the book came with
        std::u16string             _savedText;  // the text as last stored (bookmarks follow changes from it)
        bool                       _temporary{ false };  // the model shows a page that is not the book's text
        core::Access               _access{ core::Access::kFull };
        bool                       _changed{ false };  // the player changed the book this writing session
        std::optional<std::size_t> _goal;              // GoToPage target
        std::atomic<bool>          _navigating{ false };
        bool                       _dragging{ false };  // mouse button held after a press on the text
        std::size_t                _dragPage{ 0 };
        std::size_t                _dragAnchor{ 0 };  // Flash characters in that page  // bDebug: when to log the 3D book (mouse research)
        std::size_t                _locked{ 0 };  // add-only: length of the original text
        RE::FormID                 _bookID{ 0 };
        std::size_t                _editPage{ 0 };
        std::optional<Pending>     _pending;          // waiting for a page turn
        std::vector<std::uint32_t> _pendingChars;     // typed while the book was turning
        int                        _ownTurnEvents{ 0 };
        std::int64_t               _nextTurnTry{ 0 };  // steady_clock ticks: when to ask for the next turn
        bool                       _reflowQueued{ false };
        core::History              _history;
        core::History              _noteHistory;  // the note being written on (cleared when it starts or overflows)
        Action                     _lastAction{ Action::kNone };
        bool                       _lastCharWasSpace{ false };
        core::RichText             _clipboard;       // last copy, with formatting
        std::u16string             _clipboardPlain;  // what we put on the Windows clipboard for it
        bool                       _textInput{ false };  // ControlMap::AllowTextInput(true) is active
        bool                       _noteWriting{ false };  // writing goes to the note laid on the book (BookNotes)
    };
}
