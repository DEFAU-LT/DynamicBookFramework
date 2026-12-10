# NewMod: editable books, design (v1)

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
   ┌──────────────── our book.swf (thin) ──────┐    ┌──────── game/ (C++) ─────────┐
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
src/core/       Document.h/.cpp  Position.h  EditOps  Layout  Html (import/export)
src/game/       Hooks  BookSession  SwfBridge  Input  Storage  BookRegistry
src/Main.cpp    Settings  Log
swf/            book.swf ActionScript source (.as) + the .fla/.xfl it is compiled from
dist/           mirror of Data/: Interface/book.swf, SKSE/Plugins/NewMod.ini
tests/          core tests (doctest), no game needed
docs/
```

## 4. Document model (`core/`)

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

**Enter/exit:** a hotkey (INI, default `E`) while a book is open. `Esc` leaves edit mode
(a second `Esc` closes the book as usual).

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
(`_global.skse.plugins.NewMod.*`). C++ → Flash uses `Invoke` on the book movie.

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

- Only **edited** books are stored. Key = the book's form, saved as plugin file name + local
  form ID, so it survives load-order changes.
- SKSE cosave record per book: format version, key, serialized Document.
- On load/revert the session table is cleared and refilled from the cosave.
- Opening a book: stored Document if present, otherwise import the vanilla text.

## 10. Hooks (complete list for v1)

| Hook | How | Why |
|---|---|---|
| `BookMenu::ProcessMessage` | `write_vfunc(4)` on `RE::VTABLE_BookMenu[0]` | edit-mode input routing, edit hotkey |
| our `book.swf` | file in `Interface/` | the 4-function contract + slots + measuring |
| SKSE Scaleform interface | `RegisterScaleformFunctions` | Flash → C++ calls |
| SKSE Serialization | save/load/revert callbacks | per-save storage |

Compatibility: replacing `book.swf` conflicts with other mods that replace it (e.g. book UI
overhauls). `bookmenu.swf` stays vanilla in v1.

## 11. Build order (each step: works, committed, pushed)

| # | Milestone | Done when |
|---|---|---|
| 0 | Scaffolding: folders, core lib target, doctest, shared CommonLib bundle | `build.cmd` builds plugin + runs tests |
| 1 | **Spike**: our book.swf shows pages from C++; edit hotkey types into the left page; each keystroke logged in C++ | confirms Char events reach the book movie and that typing feels right |
| 2 | Core: Document, Html import/export, EditOps, Layout with fake measurer + tests | tests pass |
| 3 | Read-only books on the new system (pagination via MeasurePage, turns, notes) | vanilla books look identical to vanilla |
| 4 | Editing with re-flow (overflow/underflow, caret follows, page turn while typing) | can write 10 pages smoothly |
| 5 | Cosave storage | edits survive save/load, other saves unaffected |
| 6 | Clipboard, undo, polish | |

The spike (1) comes first on purpose: it tests the riskiest assumptions in one evening before
anything is built on them.

## 12. Risks / to confirm in the spike
- SKSE registers its Scaleform functions in the book movie (`book.swf` is loaded through the same
  `LoadMovie` SKSE hooks, so expected yes).
- Char events reach BookMenu's ProcessMessage with `AllowTextInput` on.
- The hidden measuring field matches the page field exactly (same size, format, embedded fonts).
- Render-target resolution and text sharpness on the 3D page.
- `<img>` inside text fields and how it affects measuring (images are a later milestone).
