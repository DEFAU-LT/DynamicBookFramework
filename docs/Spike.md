# Spike: C++-owned pages + typing on the page

Goal: prove the architecture end to end before building features on it.

## What the spike does
1. Book opens: our book.swf receives `SetBookText` as usual and hands the text to C++ (`OnBookOpen`).
2. C++ converts it to plain text (`core::HtmlToText`, formatting/images dropped for now) and paginates
   it with `MeasurePage` in Flash (same hidden reference field vanilla uses, so the page size matches).
3. The 4 render-target slots show `GetSlotText(i)`; page turns use the vanilla window rule, held in C++.
4. **Enter** makes the left page an input field. Typing goes keyboard -> `EditInput` -> GFx events on the
   book movie (not through the menu). **Esc** stops: the page text goes back to C++, which reflows
   every following page.
5. Edits are kept per book (form ID) until the game is closed. Not saved yet.

## Known spike limits (by design, next milestones)
- No formatting/fonts sizes/images (plain `$SkyrimBooks` text).
- Only the left page is editable; caret starts at the end of the page; no mouse.
- While typing, text past the bottom of the page scrolls inside the field; it reflows on Esc.
- No cosave: edits are lost when the game closes.
- Ctrl+V, Shift+arrows selection, Tab are ignored.

## What to look for in DynamicBookFramework.log
`Book opened` -> `Paginated: N pages in X ms` -> `Editing page P (slot S)` + `[book.swf] BeginEdit ... focus ...`
-> `Edit committed: ... pages A -> B` -> `Book closed`. Set `bDebug=true` in DynamicBookFramework.ini for every key/char.
