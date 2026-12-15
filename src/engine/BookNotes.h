#pragma once

#include "core/RichText.h"

// Notes about any book (docs/Design.md 10o). While a book is open, Shift+click brings a note over a
// page: Shift+Left click over the left page, Shift+Right click over the right one; while one is
// there, Shift+Right click shows the next item and Shift+Left click the previous one, round one list
// on every book, the relevant first: the codices marked relevant (a puzzle's own), the book's notes,
// the other codices (API SetBookCodex), the notes on other books, an empty note. A click without
// Shift sends it away; so does turning a page.
//
// The note shows its own text: it is drawn into a spare page image (a slot of the 4-page cache not
// on the open spread, the one the turning sheet uses), so the pages under it keep theirs.
//
// The notes of a book are note items (created books) pinned to it; one that leaves the player's
// inventory leaves the book too. Writing (Enter with a note up) types on the note; the first letters
// on the empty note make a new note item from a Roll of Paper ([BookNotes] bUsePaper); a full note
// continues on a new one (another roll).

namespace engine::BookNotes
{
    // input thread: Shift+press of a mouse button over the open book (a_right: the right button)
    void Click(bool a_right);
    // main thread
    [[nodiscard]] bool IsOpen();
    [[nodiscard]] bool IsUpForInput();      // input thread: a note is up (a plain click sends it away)
    [[nodiscard]] bool IsNoteUpForInput();  // input thread: a note, not a codex (Enter writes on it, even on a puzzle)
    void               CloseSoon();     // input thread
    void               Close();
    void               OnPageTurn();  // the book turned: the spare slot is needed for the turn
    void               Tick();        // every frame while a book is open: Shift+clicks held while a note settled
    void               OnBookClosing();  // first: the book still open
    void               OnBookClose();
    void               RefreshInventory();  // main thread: an open inventory list shows what changed

    // A codex (API v4): a note model whose paper shows a picture, browsed with the notes.
    struct Codex
    {
        std::string   model;
        std::string   image;  // "img://..." as the page asks for it
        float         width{ 0 };
        float         height{ 0 };
        std::string   marks;  // Flash::ShowPicture's "x,y,w,h,code;..."
        std::string   font;
        std::uint32_t color{ 0 };
    };
    // main thread, a book open (forgotten when it closes); set again: updated, redrawn if shown
    bool SetCodex(std::string_view a_id, Codex a_codex, bool a_relevant);
    void RemoveCodex(std::string_view a_id);  // empty: all; taken away if shown

    // Writing on the note (BookSession routes its input here while IsWriting): main thread.
    [[nodiscard]] bool IsWriting();  // any thread
    bool               StartWriting();  // false: nothing to write on (no paper for a new note...)
    void               StopWriting();   // keeps what was written
    void               OnOverflow();    // the note is full: the rest goes on a new note
    // undo / redo while writing: the field shows a_doc again, caret at a_caretChars (Flash characters)
    void               RestoreDraft(const core::RichText& a_doc, std::size_t a_caretChars);

    // BookSession::GetSlotText: what the slot holds while it shows a note
    [[nodiscard]] std::optional<std::u16string> SlotText(std::size_t a_slot);

    // The book's notes, in order (stored per save with the cosave).
    [[nodiscard]] std::vector<RE::FormID> NotesOf(RE::FormID a_book);
    void                                  Pin(RE::FormID a_book, RE::FormID a_note);
    void                                  Save(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type);
    void                                  Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
    void                                  Revert();
}
