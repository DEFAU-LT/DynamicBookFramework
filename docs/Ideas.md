# Ideas for later (2026-12-14)

Not started; kept here so they are not lost. Notes on how each might be done, to check before starting.

- **Making books at the tanning rack.** An immersive way to make a blank book: leather (and paper?)
  at the tanning rack gives an empty journal. Probably a constructible object recipe in
  DynamicBookFramework.esp (made by tools/makeesp, like the global), its result a book DBF treats as
  blank and writable.
- **Notes about any book.** Right click while reading a normal book: instead of the codex, the 3D
  note (NoteOverlay) swings in empty, and you can write on it: your own notes about that book, kept
  with it. Uses the same swing in/out and right-click handling as the codex.
- **Add-on: a hand-drawn map on a note, with fog of war.** A separate mod built on DBF: the map shown
  on the 3D note, drawn as if by hand (not the vanilla map texture), and only the parts you have seen
  appear on it. Needs more thinking: where the drawing comes from (one hand-drawn map revealed piece
  by piece, or pieces drawn per region/location), what "seen" means (cells visited, map markers
  discovered, distance walked), and how it is drawn on the page (the picture slots, or a texture
  painted at runtime).
- **Map add-on, more:** Marauder's-Map-style footprints (yours, maybe followers') and place names
  that write themselves in as you discover them, animated on the note.
- **Add-on: a drawing mod.** Draw with the mouse on pages and notes (sketches, maps, diagrams), saved
  with the book like the text.
- **The note from either side.** NoteOverlay swings in from the right today; let it come from the
  left too (a setting, or per caller through the API: a codex on the left page, notes on the right).
