#pragma once

// Mouse in the open book (docs/Design.md 10i). Sees the mouse through the input sink:
//   press on the text   : start writing there / move the caret there (double-click: the word)
//   drag                : select (within the page being written)
//   puzzle page         : a press on a blank moves the cursor to it
// The game's own mouse page turns (LeftEquip / RightEquip in the Book Menu) are swallowed: pages turn
// with the keys.

namespace engine::BookMouse
{
    // input thread: true when the event was a mouse event of ours
    bool Handle(const RE::InputEvent* a_event);

    // the Book Menu's mouse page turns come from a press we just handled (swallow them)
    [[nodiscard]] bool FromOurPress();
    // ... from a press for the book notes (Shift+click, or a click sending a note away): no page turn
    [[nodiscard]] bool FromNotesPress();
    [[nodiscard]] bool FromWheel();  // the wheel turned just now (its page turn is dropped while an add-on has it)

    // Book Menu opened / closed: show the cursor (bMouse) / hide it again
    void OnMenuShow(RE::IMenu* a_menu);
    void KeepCursor(RE::IMenu* a_menu);  // every frame: shown again if another menu made the game hide it
    void OnMenuHide(RE::IMenu* a_menu);
}
