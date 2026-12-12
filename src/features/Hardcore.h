#pragma once

// Hardcore writing (docs/Design.md 10b): ink is permanent.
//   - no Backspace / Delete / Cut / typing over a selection
//   - new text only after the last written character of the book (typing elsewhere jumps there)
//   - no undo (loading an earlier save is the only undo)
//   - formatting (bold, scratch out, ...) is still allowed
// Enabled with bHardcore=true in DynamicBookFramework.ini; applies to every book.

namespace features::Hardcore
{
    void Install();
    // Switches the writing rules to match Settings::hardcore (in-game settings menu).
    void Apply();
}
