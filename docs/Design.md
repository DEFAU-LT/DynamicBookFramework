# Dynamic Book Framework: editable books, design (2.0)

Status: **draft for review**. Engine facts referenced here are in `BookSystem.md`;
what went wrong before is in `PreviousAttempts.md`.

## 1. Goal and scope

Write in any book, on the page itself, in game, and have it feel like a native book.

**v1 includes**
- Every book (and note) can be edited. Unedited books show their vanilla text unchanged.
- Typing directly on the page: caret, selection, Backspace/Delete, Enter, arrows, copy/paste.
- Text flows across pages while typing: overflow pushes to the next page, deleting pulls back.
- Page turns stay vanilla (3D flip animation, sounds).
- Edits are stored **per save** (SKSE cosave).

**Later (not v1):** formatting toolbar (Book Editor overlay), runtime images, bookmarks,
export/import to `.txt`, mouse placement of the caret, journal features.

## 2. Principles (the rules that fix the old problems)

1. **C++ owns the book.** The document (text, paragraphs, page breaks) lives in C++.
   Flash never holds the only copy of anything.
2. **Pages are document positions, not pixels.** A page = `[start, end)` in the document.
3. **Re-flow only from the edit forward.** Earlier pages never move while typing.
4. **Typing happens in the real page.** No overlay copy, no ImGui window, no web view.
5. **One small, typed C++ ↔ Flash API.** Direct function calls with real arguments.
   No mod events, no Papyrus relay, no delimiter strings.
6. **Hard logic is testable without the game.** `core/` has no Skyrim code.
7. **Fewest engine hooks possible.** Vtable hooks only (no address offsets) where we can.

## 3. Architecture

```
                 ┌──────────────── Skyrim BookMenu (vanilla) ────────────────┐
                 │ 3D model, Open/Close/PageForward/PageBack animations,     │
                 │ 4 render targets, bottom bar, Take button                 │
                 └──────────┬───────────────────────────────┬───────────────┘
              calls the 4 vanilla functions                  │ ProcessMessage (hooked)
                            ▼                                ▼
   ┌──────────────── our book.swf (thin) ──────┐    ┌─────── engine/ (C++) ────────┐
   │ 4 page slots, 1 hidden measuring field,   │◄──►│ BookSession: open book state │
   │ editable field for the active page        │API │ Input: edit mode, key routing│
   └───────────────────────────────────────────┘    │ SwfBridge: the only Flash I/O│
                                                    │ Storage: cosave              │
                                                    └──────────────┬───────────────┘
                                                                   ▼
                                                    ┌──────── core/ (pure C++) ────┐
                                                    │ Document, Position, EditOps  │
                                                    │ Layout (pagination), Html    │
                                                    └──────────────────────────────┘
```

### Folder layout
```
src/core/       pure C++: BookModel (text, pages, page window), HtmlToText, Utf. Unit tested, no game code.
src/engine/     talks to Skyrim: BookSession, BookMenuHook, Flash (C++ -> swf), ScaleformApi (swf -> C++),
                EditInput, later Storage (cosave)
src/api/        public API for other mods (Papyrus + SKSE messages). Built only on engine's public calls.
src/features/   optional built-in behaviour (edit permissions, handwriting...), each switchable in the ini
src/Main.cpp    plugin entry, Settings
swf/            BookMenu.as (our class), base/book.swf (vanilla), build-swf.ps1 (MTASC + SwfSplice)
tools/swfsplice SwfSplice.exe: puts only our compiled class into vanilla book.swf
tests/          core tests (own mini runner)
docs/
```
Dependency rule: `api, features -> engine -> core`, never backwards. Add-ons use only `api/`.

## 3b. Framework, API and add-ons

Dynamic Book Framework is released as **one framework mod** (DLL + `book.swf` + ini) that works on its
own: every book (configurable) can be written in. Content lives in **add-on mods** (`addons/`), each
mostly an `.esp` + Papyrus scripts, published as separate Nexus pages that require the framework.

Rules that keep the split clean (the 2026 Core + Journal split broke on these):
1. **The framework owns all state.** Book text, pages and storage exist only in the framework.
   Add-ons never keep their own copy of a book; they ask and they tell.
2. **The API is about what, not how.** No Flash or menus. Book functions talk about books; a small
   open-book view part (page, turn to page, start/stop writing) exists for book menu replacements
   (Extended Book Menu). v1 (2026-12-12), `include/DynamicBookFrameworkAPI.h`:
   - text: GetText / GetPlainText / SetText / AppendText / ResetBook / IsEdited (book HTML, UTF-8,
     vanilla font names, `[pagebreak]`; `core::kBookExport` round-trips exactly)
   - access: GetAccess / SetAccess (per book, cosave `ACCS`) / CanWrite
   - open book: GetOpenBook / IsWriting / GetPage / GetPageCount / TurnToPage / StartWriting / StopWriting
   - events: listeners + SKSE mod events DBF_BookOpened, DBF_BookClosed, DBF_WritingStarted,
     DBF_WritingStopped, DBF_BookChanged (player edits only, once per writing session)
   - C++ plugins get it with SKSE messaging (`DBF_API::Request`), book.swf replacements through
     `_global.skse.plugins.DynamicBookFramework` (GetPage, GetPageCount, TurnToPage, IsWriting,
     StartWriting, StopWriting). Papyrus (needs the Creation Kit compiler) comes later, same functions.
   - next: bookmarks (stored as text positions, not pages), close/open the book in the menu.
3. **Anything that needs C++ stays in the framework** (typing, reflow, fonts, images).
4. **Versioned.** `GetAPIVersion()`; additions only within a major version.
5. **Proof:** the Journals add-on must be buildable through the public API alone. If it needs to
   reach inside, the API is missing something.

## 4. Document model (`core/`)

> Implemented as `core::RichText` (milestone 3): flat UTF-16 text (`\n` paragraph, `\f` page break,
> U+FFFC inline image) plus one attribute per character (style index / paragraph alignment / image
> index). Verified in game: Flash counts an inline image as one character and a paragraph break as
> one, so Flash offsets are RichText positions. Edited pages are read back from `htmlText`, checked
> against `text`. Rule: same paragraph inherits the style at the caret; Enter starts a body-style paragraph.

```cpp
struct Style  { std::string font; int size; uint32_t color; bool b, i, u; };
struct Run    { std::u16string text; Style style; };          // UTF-16, same as Flash
struct Paragraph { std::vector<Run> runs; Align align; };
struct PageBreak {};                                          // explicit break
struct Image  { std::string path; int w, h; };                // later
using Block = std::variant<Paragraph, PageBreak, Image>;

struct Document { std::vector<Block> blocks; };
struct Position { uint32_t block; uint32_t offset; };         // offset in UTF-16 units
```

- **UTF-16 offsets** match Flash text field indices directly, so caret/selection
  positions need no conversion.
- **Import:** the book's vanilla text (DESC, after alias substitution) is parsed from its HTML
  subset (`<p align>`, `<font face size color>`, `<b><i><u>`, `<br>`, `<img>`, `[pagebreak]`) into a
  Document. Unknown tags are kept as plain text so nothing is lost.
- **Export:** any range `[start, end)` → HTML for one page slot.
- **EditOps:** `Insert(pos, text)`, `Delete(range)`, `SplitParagraph(pos)`, `MergeParagraphs`,
  `ReplaceRange(range, Document)`. All return the new caret position. Undo = stack of
  snapshots of the changed blocks (books are small).

## 5. Pagination (`core/Layout`)

- `Layout` holds `pageStarts[]` (positions) and a `Measurer` interface:
  `size_t Fit(const Document&, Position start)` → how many UTF-16 units fit on one page from
  `start`, breaking at a line boundary.
- **In game** the Measurer calls Flash (`MeasurePage`), which uses a hidden text field with exactly
  the page field's size and format. `GFxMovieView::Invoke` returns the value **synchronously**,
  so pagination is plain sequential code.
- **In tests** the Measurer is fake (fixed chars per line, lines per page), so all page logic is
  testable without the game.
- Pages are computed **lazily**: only up to the pages that must be shown (+ a few ahead); the
  rest is finished in small chunks per frame (for "page x of y").
- **After an edit at page n:** pages before n are untouched; re-measure n, n+1, … and stop as
  soon as a page starts at the same position as before (the change has been absorbed).
- Explicit `PageBreak` always starts a new page. Images (later) are never split.
- Notes: same system, one page slot, page height = note height, turn delta ±1.

## 6. Rendering: the 4 slots

The engine renders book.swf 4 times per frame, calling `ShowPageAtOffset(i)` before each.
- C++ keeps `leftPage` and `setIndex` (same sliding-window rule as vanilla `TurnPage`).
- Slot `i` shows page `setIndex + i`. When the window or a page's content changes, C++ sends
  `SetSlot(i, html)` to Flash; Flash only shows/hides clips.
- `TurnPage(delta)` from the engine arrives in Flash, which forwards it to C++ and returns C++'s
  answer (true = play the flip). C++ updates the window and the slots.

## 7. Editing

**Enter/exit:**
- **Enter** starts writing (INI-configurable).
- **Activate** (the player's mapped key, default `E`) also starts writing, but only when the book
  **can't be taken** (opened from inventory/container). For a world book it stays vanilla **Take**.
- **Esc** stops writing; a second `Esc` closes the book as usual.

**On enter:**
1. `ControlMap::AllowTextInput(true)` (character events on).
2. Flash makes the field of the active page (left page by default) `type="input"` and focuses
   it, caret at the end of the page text.

**Typing:** Flash's own text field handles caret, selection and characters natively. That is
what makes it feel fluent. After each change, Flash calls
`C++.OnPageEdited(slot, htmlText, caretIndex)`:
1. C++ replaces that page's range in the Document with the parsed text.
2. Re-flows from that page (§5).
3. If the page now overflows, the tail moves to the next page. If the caret was in the moved
   part, editing moves to the next page (on the right page → turn the page forward).
4. If text was deleted, the page pulls text back from the next page.
5. C++ sends updated `SetSlot`s and the new caret position.

**Input routing** (hook `BookMenu::ProcessMessage`, vtable slot 4, no address needed):
- edit mode: forward Scaleform Char (13), KeyDown (5), KeyUp (6) events to the **book** movie
  (vanilla only sends them to the bottom bar); swallow page-turn user events.
- Ctrl+C / Ctrl+V / Ctrl+X / Ctrl+Z handled in C++ (clipboard → Char events, like the console).
- PageUp / PageDown turn pages while editing.

**On exit:** `AllowTextInput(false)`, fields back to read-only, document saved to the session.

## 8. C++ ↔ Flash API

Flash → C++ goes through functions registered with SKSE's Scaleform interface
(`_global.skse.plugins.DynamicBookFramework.*`). C++ → Flash uses `Invoke` on the book movie.

| Direction | Function | Purpose |
|---|---|---|
| engine → Flash | `SetBookText(text, isNote)` | vanilla call; Flash forwards to `C++.OnBookOpen` |
| engine → Flash | `ShowPageAtOffset(i)`, `PrepForClose()` | vanilla; local to Flash |
| engine → Flash → C++ | `TurnPage(delta)` → `C++.OnTurnPage(delta)` → bool | C++ decides |
| C++ → Flash | `Setup(pageW, pageH, isNote)` | size slots + measuring field |
| C++ → Flash | `SetSlot(i, html)` | content of one slot |
| C++ → Flash | `MeasurePage(html)` → int | units that fit on one page |
| C++ → Flash | `BeginEdit(slot, caret)` / `EndEdit()` | make a slot editable |
| C++ → Flash | `SetCaret(slot, caret, selStart, selEnd)` | after a re-flow |
| Flash → C++ | `OnPageEdited(slot, html, caret)` | after each change |
| Flash → C++ | `Log(msg)` | debug |

That is the whole API. Every call is logged with its arguments in debug mode.

**No text-injection hook is needed.** Our book.swf receives `SetBookText` and calls C++, which
looks up the book with `BookMenu::GetTargetForm()`. So v1 needs no address IDs for books at all.

## 9. Storage (per save)

- Only **edited** books are stored. Key = the book's form ID at save time; SKSE's `ResolveFormID`
  remaps it on load, so load-order changes are handled and books from removed plugins are dropped.
- All copies of a book share one text (books are base forms, like vanilla). Per-copy text is for
  Journals later.
- One SKSE cosave record `BOOK` (unique id `DBF2`, not 1.x's), versioned; format in `core/SaveFormat.h`.
- On load/revert the session table is cleared and refilled from the cosave.
- Opening a book: stored Document if present, otherwise import the vanilla text.

## 10. Hooks (complete list for v1)

| Hook | How | Why |
|---|---|---|
| `BookMenu::ProcessMessage` | `write_vfunc(4)` on `RE::VTABLE_BookMenu[0]` | edit-mode input routing, Enter/Activate/Esc |
| our `book.swf` | `Interface/book.swf` in DynamicBookFramework's own MO2 mod folder (copied by the build) | the 4-function contract + slots + measuring; vanilla file in the BSA untouched |
| SKSE Scaleform interface | `RegisterScaleformFunctions` | Flash → C++ calls |
| SKSE Serialization | save/load/revert callbacks | per-save storage |

Compatibility: replacing `book.swf` conflicts with other mods that replace it (e.g. book UI
overhauls). `bookmenu.swf` stays vanilla in v1.

## 10a. Writing session (milestone 4)

Enter starts a writing session, Esc ends it. One page at a time is the input field; the caret is
tracked as a document position, so after any reflow or page turn writing resumes in the right place.
- No scrolling: the page field is pinned at the top; when its text no longer fits (same rule as
  MeasurePage), book.swf calls `OnPageOverflow` and C++ commits, reflows, and continues at the caret.
- Arrows past a page edge move to the neighbouring page; Backspace/Delete across an edge edit the
  neighbouring character in the document.
- The book only turns when the caret itself lands on a page that is not on screen; C++ sends the
  vanilla `nextPage`/`prevPage` user event (the hook lets exactly those through) and resumes on TurnPage.
  Characters typed during the turn are buffered and replayed.
- Flash may hold one character more than the page (the paragraph it closes): BeginEdit gets the page
  length, EndEdit reports the extra so it is never added to the book.
- Selection: Shift+arrows (within the open page), Ctrl+A (the page). Clipboard: Ctrl+C/X/V; a copy
  made in a book keeps formatting and images, text from other programs takes the style at the caret;
  pasting is a document edit, so long pastes flow over pages.
- Undo/redo (Ctrl+Z/Y, core/History): full-document snapshots, 100 steps per open book. Checkpoints
  before each word, each run of deletions, Enter, cut and paste. The open page is read with PeekEdit,
  so checkpoints never interrupt typing.

## 10b. Writing modes (decided 2026-12-11)

**Normal mode** (default): complete freedom. Type, delete, insert anywhere, format, undo.

**Hardcore mode** (ini switch, applies to **all books** when on): ink is permanent.
- Ink dries **immediately**: no Backspace, no Delete, no typing over a selection. Typos stay.
- New text can only be written **after the last written character** of the book (journal style).
  Overflow therefore only ever happens at the end of the book.
- Formatting is still allowed on any text: bold, underline, and **scratching out** (a crossed-out
  style; Flash has no strikethrough, so the scratch line is drawn by book.swf over the characters).
- The only undo is loading an earlier save (storage is per save already).
Implemented as `features/Hardcore` installing `engine::EditRules` (CanDelete / AppendOnly / CanUndo);
the engine only asks the rules, so the dependency stays features -> engine. Typing, Enter or paste
anywhere else first moves the caret to the end of the book (turning pages if needed).
Ink marks (Ctrl+D cross out, Ctrl+Shift+D black out): `CharStyle::ink`, carried through Flash as
`<A HREF="dbf:cross|black">` (Flash has no strikethrough and `$SkyrimBooks_UnreadableFont` only has
digits) and drawn by book.swf (`DrawInk`) over the characters, with position-seeded jitter.
Bold/italic: vanilla book fonts exist only in Normal style (and fontconfig maps `$SkyrimBooks` with a
forced Normal style). We generate our own Normal/Bold/Italic/BoldItalic copies from the vanilla glyphs
(tools/fontgen -> swf/fonts/BookFonts.swf, faces DBF_Books / DBF_Handwritten), SwfSplice embeds them in
book.swf, and bold/italic runs are written with those faces (core/Html ExportFace; book.swf StyledFont).
The model keeps vanilla face names. fontconfig.txt is not touched.
Font mods: book.swf compares the width of a test word in `$SkyrimBooks` / `$HandwrittenFont` with our
copies at every book open; a difference means a font mod replaced the vanilla font, and then bold/italic
runs stay in the player's font (ExportOptions). Override: iBoldItalicFonts (-1 auto, 0 never, 1 always).
UI overhauls that map the book fonts elsewhere get a patch: the same copies made from their fonts
(tools/fontgen --books/--handwritten, DefineFont2 or 3), in swf/fonts/patches/<overhaul>/BookFonts.swf;
build-swf builds one book.swf per patch (dist/patches/<overhaul>/Interface/book.swf), installed over
DBF's. Patches (2026-12-15): Trattatello (Oathvein, Edge, Norden, Vel'dun UI: the same font_trattatello.swf),
Sovngarde (Drukaatie Burti), Quill (all its choices: 3 book fonts, 3 handwritings). A patch holds several
copies, vanilla's first (DBF_Books, DBF_Books2...; tools/fontgen with several --books/--handwritten): book.swf
uses the one whose width matches the mapped font (BookMenu.MatchingCopy) and hands its name to the plugin
(OnBookOpen args 4-5 -> ExportOptions booksFace/handwrittenFace). So one patch serves a font mod whose
installer only changes fontconfig.txt, and a wrong patch costs nothing. The FOMOD (fomod/, package.cmd)
recommends the patch whose font file is installed (fileDependency), else none. No patch: Untarnished UI,
Dragonborn UI, NORDIC UI, Scribes of Skyrim's other choices, the Oblivion font replacer (vanilla book fonts). Vanilla texts that use <b>/<i>
(~110) now show them as written.

## 10c. Shortcuts (configurable)

`[Shortcuts]` in DynamicBookFramework.ini: `sBold = Ctrl+B` etc. Ctrl is required, Shift/Alt
optional; the key is the character the keyboard layout produces (Skyrim sends Ctrl+letter as the
letter), so layouts like AZERTY work. Ctrl+Alt without a binding types (AltGr characters).
Commands: select all, copy, cut, paste, undo, redo, bold, italic, underline, scratch.


## 10d. Books that already have text (decided 2026-12-12)

ini `iLoreBooks`, for every book, note and letter that has visible text when found (blank books are
always editable): 0 fully editable (default), 1 add only, 2 read-only.
- **Add only**: the original text is locked. Writing starts after it; typing, Enter or paste inside it
  first moves the caret to its end; Backspace/Delete/Cut never remove it. Formatting and ink marks
  (bold, scratch out...) still work on it. Locked length = `core::LockedLength` (the untouched start of
  the original; shorter only if the book was edited freely before the setting changed).
- **Read-only**: Enter does nothing.
- Independent of the writing mode: hardcore + add only = write only at the end of the book.
- Mods override single books (`core::Access`, API in milestone 5), stored per save in the cosave
  record `ACCS` next to `BOOK`.

## 10e. Bookmarks (2026-12-12)

Ribbons in a book, stored per save (cosave record `BMRK`), per book form. A bookmark is a spot in
the text (between two characters), not a page number: pages move when the player writes, a font mod
changes letter widths, or a mod changes the text. It sticks to the text right after it
(`core::FollowEdit`, decided 2026-12-12 with the user after testing): anything inserted in front of it,
also exactly at its spot (typing, Enter), pushes it along with that text; when its text is deleted it
stays where the text was. Exception: a bookmark at the very end of the book stays at the start of what
is written there (a journal's next entry). Ambiguous edits (repeating letters) are read the way that
keeps the bookmark with its text. Optional label and color
(0xRRGGBB) for the book menu.
- API: GetBookmarkCount / GetBookmark (label, page when open, color) / AddBookmark (open book; a page
  that has one keeps it) / RemoveBookmark / GoToBookmark; event DBF_BookmarksChanged.
- book.swf replacements: GetBookmarks() -> [{page, label, color}], AddBookmark(page, label, color),
  RemoveBookmark(index), GoToBookmark(index).
- Framework shortcuts: Ctrl+M bookmark on / off, Ctrl+Shift+M next bookmark. While writing they use
  the cursor (bookmark exactly there; the cursor jumps to the next one). While reading there is no
  cursor: the open spread (marked at the top of the left page; the book turns to the next one).
  Drawing ribbons is the book menu's job (Extended Book Menu).

## 10f. Creating books in game (2026-12-12)

No DPF / DFG: DPF RE keeps its slots in one global file shared by every save, DFG keeps its forms in
the Data folder keyed by EditorID (FormIDs can change), and the original DPF had duplicate-FormID and
asynchronous-creation bugs. The engine itself does what is needed, as documented and tested by
SkyrimNet Physical Diaries (docs/BOOK_FORMS.md in zevck/SkyrimNet-Physical-Diaries, GPL-3; we use
their findings, not their code):
1. a form with a change record is written to the save; 2. on load the engine recreates 0xFF forms
before inventories resolve; 3. the save keeps only the form's flags (name, model, type: ours to
re-apply); 4. the engine allocates the 0xFF FormID; 5. FormIDs are stable within a save's timeline,
and a form the loaded save does not mention is renumbered; 6. SKSE load callbacks run after
inventories resolve; 8. a form must never leave the save while a world copy may exist (its FormID is
reused at once and the copy loads with an unrelated base: crash).

`engine/CreatedBooks`: `IFormFactory::Create<TESObjectBOOK>()`, clear kTemporary, `AddChange(kFlags)`;
copy the template's look (type tome/note, world + inventory model, bounds, item card, sounds,
keywords, weight, value; not flags, not text); title. Cosave record `CBOK` (FormID, template FormID
resolved through SKSE, title); load callback fills each form in, drops records whose form is gone
(and their text, bookmarks, access). kPostLoadGame: disable/enable world copies in loaded cells (their
3D was built while the form was empty). A created book always has a stored text (empty at first), so
what the game reads for a form without a plugin is never shown; its original text is empty.
Created books are never removed (fact 8). Other mods reading a created book's text through
GetDescription get nothing for now (a GetDescription hook could serve it later).
API: CreateBook(template, title) (main thread) / SetBookTitle / IsCreatedBook. In game: SKSE Menu
Framework > Dynamic Book Framework > My books (title + a carried book to copy the look of; rename), for
looks the crafted blanks do not offer.
Blank books (2026-12-15, engine/BlankBooks): DynamicBookFramework.esp (tools/makeesp, now with
Skyrim.esm as master) holds DBF_BlankJournal (0x801, looks like JournalLowPoly01) and DBF_BlankNote
(0x802, Note01), crafted at the tanning rack (DBF_RecipeBlankJournal: 1 Leather + 4 Roll of Paper;
DBF_RecipeBlankNote: 1 Roll of Paper; listed once the player has paper). Every copy of a plugin item
shares one text, so the player never gets the blank: each recipe's createdItem is pointed (at
runtime) at a spare created book templated on the blank and named like it; crafting hands it over
directly (one item arrives, so HUD mods that announce every new item show one notification), and the
TESContainerChangedEvent of its arrival makes the next spare. The two spares are in the co-save
(BSPR) and reused on load while unused; on revert the recipes point back at the blanks until
kPostLoadGame / kNewGame. Fallbacks (one notification more): a blank that reaches the player (older
save, console) is replaced by a created book per copy; a crafted spare handed out a second time
(should the crafting menu keep its first createdItem) keeps one copy, the others become books.
Names: crafted books keep the blank's name; the settings page (My books) renames any created book
the player carries.
Optional [General] bInkAndQuill: StartWriting (book or note, not puzzles) needs Skyrim.esm Inkwell01
(0x4C3C6) and Quill01 (0x4C3C8) carried, not used up.
Catalog of looks (decided 2026-12-12): belongs to Extended Book Menu, with real 3D previews drawn by
the game (always the installed meshes / texture overhauls; flat cover images would be guesses). The
framework will then add an API listing every distinct look loaded by the game (model + texture swap +
tome/note + a representative name + plugin, identical looks merged). Until then the fallback page
only offers the books the player carries.

## 10g. Fill-in-the-blanks writing (2026-12-12, for the Transcription Framework)

A book page can show blanks ('_') that the player deciphers (`core::FillIn`, unit tested). Rules
decided with the user:
- typing fills the blank at the cursor and moves to the next unsolved blank (solved ones skipped);
  after the last blank further letters are ignored; Backspace takes back the letter before the
  cursor, Delete the one at it; arrows / Home / End move between unsolved blanks
- Enter submits everything typed: one attempt, and every Enter costs magicka (SpellScribe's rule).
  Right letters stay in ink, wrong ones vanish (nothing remains of them)
  - exactly one letter typed = a probe: every other place where that letter appears is shown in
    handwriting as a hint, until the player types again (a memory game for beginners)
  - several letters = writing (a word, the whole line: for players who can read the script or have
    the codex open): no hints, otherwise one Enter would reveal everything
- given letters (mastered ones, auto-filled by default) are solved from the start
- easy mode (the Transcription Framework's setting, default on; API v2 KeepFillHints): once a
  letter is found right, its other unsolved places stay shown in faded ink until solved
- when every blank is solved, Enter finishes the puzzle (SpellScribe: the spell is learned)
- brute force is allowed; nothing but the magicka per Enter limits it
- a solved puzzle stays in the book (user, 2026-12-12): the cipher text with the handwritten
  transcription under it is stored as the book's text (saved with the game), so the player can come
  back to compare runes and letters; the tome is not consumed
- progress on an unsolved puzzle (solved letters) is kept per book and saved with the game; typed but
  unsubmitted letters and hints are not
Engine (`engine/FillSession`, 2026-12-12): BeginFill shows the page on the open book through
`BookSession::ShowDocument` (model only, never stored; `_temporary`); while active, EditInput sends
letters (upper-cased) and Backspace / Delete / arrows / Home / End / Enter to FillSession, the menu
hook swallows menu input, and Esc closes the book (typing mode may keep it from arriving as Cancel);
writing cannot start. Enter sends kFillEnter (the owner reads GetFillTyped, calls JudgeFill and maybe
ShowFillHints) or kFillDone. FinishFill(html) keeps a page as the book's stored text
(`KeepDocument`: shown own text first so bookmarks follow), FinishFill(nullptr) shows the own text
again. Closing the book drops the fill-in. A replaced document (SetText...) ends it.
bDebug test: a book titled "Puzzle Test" (Create a book) plays a sample incantation through the
public API only (api/Api.cpp TestPuzzle).

## 10h. Transcription Framework + SpellScribe rebuild (planned, 2026-12-12)

Old versions' source is lost; rebuilt on the 2.0 API (analysed from the released DLLs' strings, files
and screenshots). Three layers:
1. Dynamic Book Framework: fill-in-the-blanks (10g), temporary page text, created books.
2. Transcription Framework (separate mod, reusable by other mods): puzzles registered by book, the
   puzzle page (cipher text in a script font + blanks), checking guesses (10g), letter mastery (a
   letter is mastered after N correct transcriptions; mastered letters are auto-filled, on by
   default, a setting), the mastery popup (own SWF overlay, replacing the PrismaUI one: rune fading into the
   letter + progress bar), the codex.
3. SpellScribe: every spell tome found at game start (spell remembered, instant learning turned off:
   no SkyPatcher list), lore-friendly incantations generated per spell (school, effects, delivery,
   name; deterministic; longer for higher levels; Read The Spell Incantation `_DESC.ini` files override),
   magicka cost per Enter (guess), regen paused during a puzzle, exhaustion debuff, learning the spell.
Settings in SKSE Menu Framework (no PrismaUI / PMCM).
Codex (built last): a real note item, readable normally, that appears after Shalidor's Insights. Its
page is the key drawing; each mastered letter appears in every spot that has it (drawn by book.swf
over the image). Assets ready (2026-12-12): Recovered/SpellScribe/codex/magescript_key_blank.png
(the old SpellScribe key, 800x1280, all 49 letters erased, nothing is decoration) and
magescript_key_slots.json (one spot per letter: letter, x, y, w, h). During a puzzle a hotkey
brings the codex note in over the tome (two books open at once) and sends it back; first as a flat
overlay, then as the real 3D note once the book menu's 3D scene is researched (shared with Extended
Book Menu).
Old bugs to avoid: words split across lines (letter-spaced text broke mid-word), typed text passed
through a watched file, hand-kept spell mod list.

## 10i. Mouse (decided 2026-12-12, research next)

- Reading: a click on a page starts writing at the nearest spot in its text. Pages turn with the
  keys only; vanilla's left/right click page turning goes. (Page-edge turning was tried and dropped:
  words at the edge of a page must stay clickable.)
- Writing: a click places the cursor (either visible page), dragging selects, a double-click selects
  a word.
- Fill-in puzzles: a click on a blank moves the cursor there.
Hard part: the pages are render targets on the curved 3D book, so a screen point must be traced
through the camera onto the page mesh (-> page texture coordinates -> TextField.getCharIndexAtPoint).
Research: the book NIF's page nodes / UVs and their screen projection, showing the cursor in the
Book Menu, vanilla's click page turning. Shared with Extended Book Menu (3D book, codex note).

## 10j. Page pictures (API v3, 2026-12-12)

ShowPagePicture(side, image, w, h, marks, font, colour, backdrop): book.swf `ShowPicture` adds
`Picture_mc` to the slot of that page (BookSession::SlotForSide): a text field holding one
`<img src='img://...'>` (the game loads textures for text fields; its gutter measured with
getCharBoundaries), fitted into the page (notes: the stage height), then each mark as its own text
field, the letter centred in its spot. backdrop: a paper sheet with a shadow under it. Removed by
HidePagePicture, a page turn (TurnPage) or the menu closing. Used by the Transcription Framework's codex.
The image must be registered with the game's image loader first, or the field shows the missing-image
placeholder: the game does it only for images in the book's own text (SendBookText ->
BookMenu::PreloadImagesFromText, AE 51055: a BSScaleformExternalTexture per <img>, PNG or DDS, kept
in BookMenu+0x50 until the menu closes). Flash::PreloadImage calls that function with just the
picture's tag, every time it is shown (AE only for now). Only a PNG is registered under its path
(LoadPNG keys it by the src); a DDS is keyed by its texture's own name and is not found. The key
is a CRC32 (case-sensitive) of the path as ExtractImgSrcPath leaves it: lower-cased and with '/'
turned into '\\' (its table maps both), in place, in the text the page then shows (seen in the log:
"img://textures\\interface\\...png"). So the src we give the page is lower-cased too, or the lookup (LoadImage, AE 84468)
misses and the field shows the placeholder.

- Version 5 (2026-12-14): ShowPagePicture2 takes PageMark2 marks, each with a font (an index into the
  fonts given) and an optional colour; book.swf's marks string became "x,y,w,h,letter[,font,colour]"
  with the fonts "a|b|..." (old marks still work: font 0, the picture's colour). For SpellScribe's
  Mage's notes: a Mage Script glyph and its Latin letter on one drawing.
- Version 6 (2026-12-14): SetBookCodex2, a codex for the browsing list with PageMark2 marks (fonts
  "a|b" in Codex.font, book.swf picks each mark's): SpellScribe's Mage's notes, browsed on any book.
- Version 7 (2026-12-14): picture layers. ShowPagePicture3 / SetBookCodex3 take PictureLayer images
  placed in the picture (x, y, w, h in its pixels): the image string becomes "base|layer@x,y,w,h|...";
  Flash::ShowPicture registers every image with the loader; book.swf draws the base, each layer in its
  rectangle, then the marks. SpellScribe's notes: a text page with a figure set into it.

## 10k. A note laid on the page (API v3, 2026-12-13)

ShowPageNote(model, nullptr) / HidePageNote / HasPageNote, `engine/NoteOverlay`. LoadBookModel
(AE 51058) Demands the book's model, clones it into BookMenu runtime bookModel and attaches it to
the UI 3D scene. We Demand + Clone the note's reading model (its inventory model, Note01\Note01.nif)
and attach it under bookModel.
- Open shape: the clone has no animation and would stay folded. When any note is read, its parts'
  local transforms are recorded (PreDisplay, frames 150/400/900 of a note) into
  Data/SKSE/Plugins/DynamicBookFramework_NotePose.txt; the clone's animation controllers are removed
  and the pose applied every frame.
- Its paper ('Base Page1', a copy of the material) shows the right page image 0x6A, the UVs mapped
  onto the book's page box (book u 0.033..0.699 v 0.028..0.949, note u 0.107..0.949 v 0.042..0.935:
  the book's paper texture holds page edges on its right). What is drawn there (ShowPagePicture(1),
  the codex and its letters) is on the note. Meanwhile the book's right page ('Base Page2') shows its
  own paper (render target index -1), so the drawing is on the note only.
- Placed from the right page's corners measured relative to the book model, sized from the model's
  bound radius, plus the player's fine-tuning ([PageNote] offset, size, lean, turn). Swings in from
  behind the book round its right side (fSlideSeconds, default 0.7 s) in AdvanceMovie; detached when gone.
- A page picture hidden while the note is there stays until the note has left (HidePictureWhenGone).
- Closing: the first kHide starts the book's closing and the note swings away meanwhile
  (fCloseSlideSeconds, 0.7 s); the last kHide (closeMenu set) or kForceHide drops it with the menu.
  Holding the close back froze the game.

## 10l. The black right page (2026-12-13)

Symptom: on some tomes (Conjuration, Restoration) under a Mage Script puzzle the right page image was
black with one diagonal line of paper. RenderPagesToTargets (AE 51052) does, for each page image
0x69+i: ImageSpaceManager effect 0x22 copies the paper (runtime pageTexture) into it (the call at
+0x6C), ShowPageAtOffset(i), SetRenderTarget, Display. Measured (a diagnostic build, since removed): before the
first copy no primitive topology is set and the effect sets triangle list; before a later copy
Scaleform has left line strip after drawing the previous page, and the effect keeps it (the renderer's
state cache believes triangle list is still set): the paper quad is drawn as its outline and diagonal.
Which topology Scaleform leaves depends on what it drew last, hence the tome and text dependence.
Fix (engine/PageFix; SE and AE, always on; not VR): the paper copy's call (AE +0x6C, found by its
bytes) is hooked; before each later copy the topology is set to the one the first copy used
(triangle list).
Wrong leads, removed: a dead pageTexture pointer (Faster Textures), shared page materials, clipped
text fields, clearing the targets (transparent, then opaque), the blending.
The `[diag]` diagnostic that found this was removed on 2026-12-15.

## 10m. Books from 1.x (2026-12-13; removed 2026-12-15)

There was an importer (settings menu "Books from 1.x", engine/Migration, core/OldBooks) for the text
1.x kept in Data/SKSE/Plugins/DynamicBookFramework/ (.ini mappings, books/*.txt, save blocks). Removed:
a player who wants an old book back creates a book and pastes the text (the installer says so). The
code is in git history (before 2026-12-15).

## 10n. Reading and writing animations (2026-12-13, through Offset Movement Animation 2026-12-14)

The player reads or writes while a book is open: standing, sitting or riding, the upper body only.
Needs Open Animation Replacer, Offset Movement Animation (a behavior patch by Xing & GiraPomba, run
through Pandora or Nemesis) and an unpaused Book Menu (Skyrim Souls RE). Without them books work the same.

- **State**: `DynamicBookFramework.esp` (light plugin, made by `tools/makeesp/make_esp.py`, no
  Creation Kit needed) holds the global `DBF_BookState` (0x800): 0 no book, 1 reading (any book or
  note), 2 writing (writing mode). `engine/BookAnimations` sets it every frame in the Book Menu's
  PreDisplay, clears it when the book starts closing and on load/new game.
- **Why a global**: OAR's custom-condition API is GPL-3 and DBF is MIT; a global needs no code from
  OAR, and its stock `CompareValues` condition reads it.
- **The overlay**: Offset Movement Animation plays a looping clip (animations/GPMAOffsetAnimation.hkx)
  over whatever the body is doing, started by the anim event `OffsetGPMA` and stopped by
  `OffsetGPMAStop`; `iGPMAOffsetType` 0 = both arms and the upper body; `bGPMAInstalled` is true when
  its patch is in the behaviours. On the main thread, when the props are asked for, DBF starts it (if
  installed) and stops it when the book closes.
- **Configs** (`data/Meshes/actors/character/animations/OpenAnimationReplacer/DynamicBookFramework`):
  `Reading` (state 1: idlebook_onepage / idlebook_pagesturn) and `Writing` (state 2:
  idlewriteledgerwrite) replace that clip as `_variants_GPMAOffsetAnimation`, player only (IsActorBase
  Skyrim.esm 7), interruptible so the clip follows the state. Clips from the 1.x journal mod. The first
  version replaced mt_idle and the chair idles per pose (ReadingStanding ... WritingSitting); those
  folders are gone (their configs shipped disabled for installs that still have them).
- **Props**: an OAR clip carries no anim objects (vanilla loads them through the idle's behaviour), so
  `BookAnimations` attaches the vanilla ones (Skyrim.esm ANIO: AnimObjectBook 0x9920D, AnimObjectQuill
  0xEA339) to the skeleton node each model names in its "Prn" extra data (AnimObjectL/R), only while
  the overlay plays: the book while reading, the same book and the quill while writing.

## 10o. Notes on any book (2026-12-14)
Clicks while a note settles (2026-12-15): a Shift+click while a note is still sliding onto the page or
swinging in over another waits (up to 3 kept, in order; BookNotes::Tick, every frame after
NoteOverlay::Tick) and runs once it has landed: two swinging in at once took the page image of the one
under from it. Closing the note, a page turn or the book closing drop the waiting clicks.

Notes the player writes about a book, laid over its pages on the 3D note (NoteOverlay), each one a
note item in the inventory.
- **Clicks** (BookMouse, Shift held): nothing up: Shift+Left click lays the first item over the left page,
  Shift+Right click over the right page. Something up: Shift+Right click the next item, Shift+Left click
  the previous one, round the list. A click without Shift sends it away; a page turn too.
- **One list on every book**, the relevant first (BookNotes::Items): the codices marked relevant (a
  puzzle's own), the open book's notes, the other codices, the notes on other books, the empty note. The
  item up is kept by what it is (not its place), so the list may change under it.
- **Codices** (API v4, SetBookCodex/RemoveBookCodex, 2026-12-14): a mod hands the open book its codices
  (TF: every codex the player carries, on kBookOpened; the puzzle's own marked relevant). Drawn like a
  note: into the spare slot (Flash::ShowPicture), so on either page. No codex key: one system, Shift+click.
  ShowPageNote (v3) still lays a note showing the right page's image, for other callers.
- **Its own surface**: the pages under the note keep their text. The book menu renders 4 page images
  (0x69..0x6C) every frame, one per slot of the page cache; the open spread uses two (the book model's
  'Base Page1' / 'Base Page2' materials say which), the turning sheet the others between turns only. The
  note's paper shows a spare one (BookNotes::SpareSlot: not used by those two materials nor by the
  model's spread), and BookSession::GetSlotText gives that slot the note's text. A turn needs every
  slot: the note goes away first (BookSession::TurnPage -> BookNotes::OnPageTurn).
- NoteOverlay takes a side (the left page is the right one mirrored about the spine; it swings out to
  the left) and the page image its paper shows (0x6A for the codex, which also hides the right page's own
  image while it lies there: remembered and put back, not assumed to be 0x6A).
- **Browsing is animated**: the next item swings in on top of the one there (NoteOverlay::ShowOnTop: two
  sheets; the new one lies a little toward the camera), the old one lying still with its own text in its
  own spare slot (BookNotes' Under; the spread uses 2 of the 4 slots, the two sheets the other 2) until
  the new one has landed. Whether a sheet shows the right page's image (ShowPageNote) or its own is a flag
  (ownImage), not the image number: a spare slot can be 1 (0x6A) after page turns, which once made every
  Shift+click start the list again.
- **Writing**: Enter with a note up writes on it (BookSession::StartWriting hands over: _noteWriting; its
  typing, keys, paragraphs and formats go straight to the spare slot's field; Ctrl+Z/Y/C/X/V/A work on
  the note: its own undo history, cleared when it starts or splits; paste takes the Windows clipboard's
  text; bookmarks stay with the book). Esc, a click, browsing or closing keeps what was written.
- **Items**: a note is a created book that looks like Skyrim.esm's first note (CreatedBooks), titled
  "Notes on <book> part n", with its text in Storage; it is made when the empty note gets its first letters
  and needs a Roll of Paper (Skyrim.esm 0x33761), used up unless [BookNotes] bUsePaper is off. A full note
  (BookSession::OnPageOverflow -> BookNotes::OnOverflow: what fits stays, measured like a page) continues
  on a new note (another roll; none: the rest is dropped, with a message). The book keeps the list of its
  notes (cosave NOTS); one not in the player's inventory is not shown (gone with the item). A note item
  read on its own is a normal DBF note, readable and writable.
- Stage 1: the surface, both sides, browsing, the empty note. Stage 2: writing, the items, paper, the
  codices in the one list. Left note default 4.3 toward the player.

## 11. Build order (each step: works, committed, pushed)

| # | Milestone | Status |
|---|---|---|
| 0 | Scaffolding: core lib, tests, shared CommonLib bundle, swf build (MTASC + SwfSplice) | done |
| 1 | Spike: C++-owned pages, Enter/Esc editing, reflow on Esc, caret keys | done, works in game |
| 2 | **Save per save game** (cosave): edited books survive save/load | done, works in game |
| 3 | **Keep formatting and images**: RichText (core/RichText, core/Html), save format v2 | done, works in game |
| 4 | **Native editing**: both pages, live reflow while typing, caret crosses pages, mouse, undo, clipboard | keyboard writing, selection, clipboard, undo work in game; mouse to be discussed when we get there |
| 4b | Hardcore mode (10b), formatting shortcuts, configurable shortcuts (10c) | built, testing |
| 5 | Public API (SKSE messages); the Journals add-on was replaced by crafted blank books (10f) | done |
| 6 | Release 2.0 on the existing Nexus page (1.x kept under old files, not save-compatible) | |

## 12. Risks
Confirmed by the spike: SKSE natives exist in book.swf; Char events reach the field (via our input
sink, not the menu); measuring matches the page; GFx ignores raw key events for this movie (caret keys
are done in AS). Still open:
- Render-target resolution and text sharpness on the 3D page.
- `<img>` inside text fields and how it affects measuring (images are a later milestone).

## Game versions (2026-12-15)
One DLL (CommonLibSSE-NG) for SE 1.5.97, AE 1.6 / 1.7 and VR. Two places call the game by Address Library
ID, mapped AE -> SE with alandtse/skyrim_vr_address_library se_ae.csv (consecutive IDs in this range,
function sizes agree on both sides):
- BookMenu page rendering: AE 51052 = SE 50121. The paper copy's call inside it is found by its bytes
  (`lea r9d,[reg+first page]` ... `mov edx,0x22` ... `call`), AE at +0x6C; not found: no fix, a warning.
- BookMenu::PreloadImagesFromText: AE 51055 = SE 50124. Called only if it starts with `test r8d,r8d`.
VR: both skipped (its book menu was not looked at). Tested in game: AE 1.7.104 only.
