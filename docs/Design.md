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
addons/         separate Nexus mods built on the public API (first: Journals)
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
runs stay in the player's font (ExportOptions). Override: iBoldItalicFonts (-1 auto, 0 never, 1 always). Vanilla texts that use <b>/<i>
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

## 11. Build order (each step: works, committed, pushed)

| # | Milestone | Status |
|---|---|---|
| 0 | Scaffolding: core lib, tests, shared CommonLib bundle, swf build (MTASC + SwfSplice) | done |
| 1 | Spike: C++-owned pages, Enter/Esc editing, reflow on Esc, caret keys | done, works in game |
| 2 | **Save per save game** (cosave): edited books survive save/load | done, works in game |
| 3 | **Keep formatting and images**: RichText (core/RichText, core/Html), save format v2 | done, works in game |
| 4 | **Native editing**: both pages, live reflow while typing, caret crosses pages, mouse, undo, clipboard | keyboard writing, selection, clipboard, undo work in game; mouse to be discussed when we get there |
| 4b | Hardcore mode (10b), formatting shortcuts, configurable shortcuts (10c) | built, testing |
| 5 | Public API (Papyrus + SKSE messages) + first add-on: Journals | |
| 6 | Release 2.0 on the existing Nexus page (1.x kept under old files, not save-compatible) | |

## 12. Risks
Confirmed by the spike: SKSE natives exist in book.swf; Char events reach the field (via our input
sink, not the menu); measuring matches the page; GFx ignores raw key events for this movie (caret keys
are done in AS). Still open:
- Render-target resolution and text sharpness on the 3D page.
- `<img>` inside text fields and how it affects measuring (images are a later milestone).
