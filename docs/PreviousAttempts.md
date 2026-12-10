# What was tried before (reconstructed from recovered files)

Source code was lost. This is rebuilt from the recovered DLLs (log messages, function names, source
file names), Papyrus sources, Flash projects, screenshots and configs in `Repos\Recovered\`.
The May 2026 Extended Book Menu SWF (the one with working on-page typing) has **not** been found yet.

## Timeline

### 1. Dynamic Book Framework v1 (Jun to Sep 2025)
Files: `BookMenuWatcher`, `SetBookTextHook`, `BookUIManager`, `FileWatcher`, `SessionDataManager`,
`ImGuiMenu`, `InputListener`, `ModEventHandler`, `ModelManager`, `PapyrusFuncs`, `Settings`, `Utility`.
- **Text source:** `.txt` files mapped to book titles in INIs. Custom markup converted to HTML:
  blank line = paragraph, 2+ blank lines / `[pagebreak]` = page break, `[IMG=path|w|h]`, `[bookmarkN]`.
  A "raw HTML marker" let a file skip the conversion.
- **Injection:** hook on the `Invoke("SetBookText")` call (AE 51054+0x318, SE 50123+0x314); the
  whole book's HTML replaced the vanilla text.
- **Images:** extra `BSScaleformExternalTexture::LoadPNG` into the BookMenu texture array.
- **Save-aware journal:** entries stored per save in the SKSE cosave, with `_SaveHistory.log` to
  rebuild the save chain.
- **Live refresh:** a file watcher re-sent `SetBookText` when a `.txt` changed, so **the whole book
  was re-paginated on every change**.
- **Editing, attempt A:** ImGui window "Dynamic Book Editor" (SKSE Menu Framework), outside the book.
- **Editing, attempt B:** `ToggleEditMode` in book.swf + a separate **TextInputOverlay** custom menu
  opened from Papyrus (`UI.OpenCustomMenu`). Both pages copied into the overlay with font info,
  edited there, then sent back as `DBF_PageEdited`. Communication through ~12 SKSE mod events
  (`DBF_*`) relayed C++ <-> Papyrus <-> Flash, payloads joined with `|` and `[|||]`.

### 2. Dynamic Journal (Oct 2025)
Separate plugin that auto-writes journal entries from game events (location discovery) using JSON
entry pools and location overrides. No editing.

### 3. Core + Journal split (Mar to Apr 2026)
- **Core** (`DynamicBookFramework.dll`): text injection, cosave, file watcher, Papyrus API
  (`AppendToFile`, `OverwriteBook`, `ReloadDynamicBookINI`), plugin messaging API (`AddDynamicText`,
  `OverwriteBook`, `ExcludeBook`, `ReloadBookMappings`, `EditorBookListRefresh`), DAF integration.
- **Journal** (`DynamicBookJournal.dll`): **PrismaUI (HTML/JS) editor**, i.e. a web textarea outside
  the book: book list sidebar, create/rename books, bookmarks (Page Up/Down hotkeys), font list
  (`$HandwrittenFont`, `$DaedricFont`, `$DwemerFont`...), book covers from models, new book forms
  created at runtime through DPF.
- OAR animations: writing in a ledger (standing, on a chair) and reading.

### 4. Back to Flash, on-page editing (May 2026)
- `book.swf` project gained **Toolbar**, **Bookmarks**, **KeybindsList** symbols inside the page movie.
- `bookmenu.swf` (BookMenuExtended) got a new bottom bar.
- A **Book Editor overlay** was being designed (mockups in `Recovered\Designs`): left tool list
  (Edit Text, Text Style, Page Options, Bookmark, Preview, Export), right panel (B/I/U/S, lists,
  alignment, font family/size/colour, line height, letter spacing, add/duplicate/delete page).
- **Typing directly on the page worked** (screenshot), but not fluently.
- AS2 class code lost; only the Flash layouts survive.

## Patterns that caused problems (don't repeat)
| Pattern | Problem |
|---|---|
| Whole book re-sent through `SetBookText` on every change | full re-pagination, page/caret jump, "weird" behaviour |
| Text edited in a copy (overlay, ImGui, web textarea) instead of the page | never feels native, sync issues |
| Flash text field as the source of truth | page boundaries only exist as pixels in Flash |
| Mod events + Papyrus relays with `|` / `[|||]` payloads | slow, fragile, breaks on those characters |
| Several plugins (Core, Journal, Dynamic Journal) talking through messages | scope grew before the core worked |

## Worth keeping
- Hook point on `SetBookText` (now verified in Ghidra) and the image loading approach.
- Save-aware storage idea (cosave), if per-save text is wanted.
- `skse.AllowTextInput` for typed characters.
- Fonts list (`$HandwrittenFont` etc.), writing animations, Book Editor UI design.
