# Side Notes: the split (design, 2026-12-15)

Notes about any book, the codex and Mage's notes browsing (Shift+click), the 3D note laid on the page,
writing on it: today `engine/BookNotes` and `engine/NoteOverlay` in the Dynamic Book Framework. They
become their own mod, **Side Notes** (`SideNotes.dll`, repo `Repos/SideNotes`, "a Dynamic Book Framework
add-on"), talking to the framework only through its API.

## What the browsing code uses today (mapped 2026-12-15)

From the framework, ~1,300 lines of BookNotes + NoteOverlay call:
- Flash: BookMovie, ShowPicture / HidePicture (slots), BeginEdit / EndEdit / SetFocus, RefreshSlots,
  MakeMeasurer (does a text fit a page).
- BookSession: IsOpen, OpenBook, IsNoteOpen (a note read on its own), SlotForSide (the spare page image),
  StopWriting, PageExportOptions.
- core: RichText, ImportHtml / ExportHtml / ToUtf16 (the stored text of a note).
- Storage::Find / Set (a note's text), CreatedBooks::Create / IsCreated (note items).
- Settings: the note's place (offset, tilt, turn, size, lift), slide times, bUsePaper, bDebug.

Into it, the framework calls:
- BookSession: SlotText (a slot showing a note's text), OnPageTurn, OnOverflow, StartWriting /
  StopWriting / IsOpen / Close (writing on a note, a plain click sends it away), RestoreDraft (undo/redo
  on a note: the session keeps the note's history).
- BookMouse: Click (Shift+L/R), IsUpForInput / CloseSoon. EditInput: IsWriting, IsNoteUpForInput (keys
  go to the note, even on a puzzle).
- BookMenuHook: Tick (every frame), OnBookClosing / OnBookClose, Reset, PagesUnderNotes (the book page
  whose image a note shows is drawn as paper), CapturePose (a vanilla note read: its open pose).
- Storage: Save / Load / Revert of the notes pinned to books (record after CBOK).
- API: ShowPageNote / HidePageNote / HasPageNote (v3, now unused by our mods), SetBookCodex (v4-v7:
  Transcription Framework's codex, SpellScribe's Mage's notes), RemoveBookCodex.

## 1. The framework's add-on interface (DBF API v8)

An add-on registers once (kPostLoad) and gets the book menu's events and services. Kept small and
general (the map and drawing add-on ideas would use the same):

    struct IBookAddon {                          // implemented by the add-on
        virtual void OnBookOpened(uint32 book);  // and OnBookClosing / OnBookClosed / OnPageTurn
        virtual void OnFrame(float seconds);     // every frame of the open book (AdvanceMovie)
        virtual bool OnMouse(int button, bool shift, int side);  // true: taken (Shift+click, a click away)
        virtual bool WantsKeys();                // keys go to the add-on's edit (a note), even on a puzzle
        virtual const char* SlotHtml(int slot);  // a page image the add-on draws (its note's text)
        virtual void OnEditOverflow();           // the text being edited no longer fits
        virtual void OnNoteRead(void* niNode);   // a vanilla note opened (its pose)
    };
    // services, on IFramework8:
    RegisterAddon(IBookAddon*)
    SpareSlot(side) -> slot; RefreshSlot(slot); ShowSlotPicture(slot, ...); HideSlotPicture(slot)
    CoverPageImage(image, bool)                 // that book page draws paper while an add-on shows it
    BeginEdit(slot, html, caret) / EndEdit() -> html / SetEditFocus(bool) / IsEditing()
                                                // the framework's editor, its keys, formats, undo, copy/paste
    FitsPage(html) -> bool; PageHtml options    // measuring and exporting as the book does
    GetBookHtml(book) / SetBookHtml(book, html) // a book's stored text (created books: CreateBook exists)
    IsCreatedBook(book)
    TakeLegacyNotes(...)                        // the pins an older save kept in the framework's record

The editing undo history moves from "the note's history" in BookSession to the editor's own history for
any add-on edit, so the add-on gets undo/redo and copy/paste for free.

## 2. Side Notes (SideNotes.dll)

BookNotes and NoteOverlay move in as they are, their framework calls replaced by the interface above.
Its own settings (SKSE/Plugins/SideNotes.ini, the note's place, slide times, paper; read once from the
framework's [PageNote] / [BookNotes] when it has none), its own settings page, its own co-save (the
notes pinned to books; an older save's pins taken from the framework once).

Its public API (`SideNotesAPI.h`, requested by message like the framework's):

    RegisterCodex(id, {model, image, w, h, layers, marks, fonts, color, item})  // once; shown while `item`
                                                                                // is carried (0: always)
    SetMarks(id, marks...)        // its letters changed: redrawn if shown
    SetRelevant(id, book)         // listed first on this book (0: none)
    RemoveCodex(id)
    PinNote(book, note)           // a note shown with this book's notes

A codex registered once replaces today's "set it again on every book opened". Examples for modders in
the API header (a treasure map, a cipher key that fills in, a quest clue pinned to a journal, a layered
picture).

## 3. Compatibility while switching

The framework keeps its v3-v7 calls: SetBookCodex* / RemoveBookCodex / ShowPageNote are forwarded to
Side Notes when it is installed (its interface found at kPostLoad), and do nothing without it (logged
once). So an older Transcription Framework or SpellScribe keeps working with Side Notes; then both
switch to the Side Notes API (optional: tomes and puzzles work without Side Notes, only the codex and
the Mage's notes browsing need it).

## Progress

- Phase 1, step 1 (2026-12-15): `engine/Addons` (IBookAddon, the registry) and `engine/NotesAddon` (the
  notes as the one add-on, registered at load). The session (slot text, page turns, writing, overflow,
  undo/redo, a plain click), BookMouse (Shift+click, a click sending a note away), EditInput (keys to a
  note), BookMenuHook (closing, the menu gone, every frame, the page under a note, a note's pose) reach
  the notes only through the registry. Still direct, by design until phase 2: Api.cpp (codex and page
  note calls: to be forwarded to Side Notes) and Storage (the pins: to Side Notes' own co-save).

- Phase 1, step 2 (2026-12-15): API v8 in DynamicBookFrameworkAPI.h: IBookAddon (public, plain types:
  SlotHtml as UTF-16 the add-on keeps, RestoreDraft as HTML, TakesKey / OnNoteRead as void*), and
  RegisterAddon (wrapped as an engine add-on: api/Api.cpp PublicAddon), IsNoteOpen, SlotForSide, GetEditKey,
  RefreshSlots, Show/HideSlotPicture, Begin/EndSlotEdit, SetEditFocus, FitOnPage, PageHtml; with GetText
  / SetText / CreateBook / IsCreatedBook / GetOpenBook / StopWriting already there, everything the notes
  use. Next: the Side Notes repo, the notes moved to it on these calls.

- Phase 2 (2026-12-15): the notes (BookNotes, NoteOverlay) moved to Repos/SideNotes; their framework
  calls go through the API (SideNotes/src/engine/Host). The framework forwards SetBookCodex* to add-ons
  (IBookAddon::SetCodex), retires ShowPageNote (no-op, logged once), keeps an older save's pins (NOTS)
  until Side Notes takes them (TakeLegacyNotePins), and has no note settings any more (its ini keeps
  [PageNote] / [BookNotes] for Side Notes' first start). Its engine/BookNotes, NoteOverlay and
  NotesAddon files are one-line stubs, to delete.

## 4. Order of work

1. DBF v8 interface; BookSession's note-specific editing generalised to add-on edits; BookNotes and
   NoteOverlay still inside, already talking through the interface (everything keeps working).
2. Side Notes repo (build scripts, compile check, tests like the others); BookNotes + NoteOverlay moved
   out; settings, menu, co-save, migration; DBF forwards the old calls.
3. Side Notes API; the Transcription Framework and SpellScribe switch to it.
4. FOMOD and package.cmd for Side Notes; requirements in the other mods' FOMODs.
