#pragma once

// C++ -> book.swf calls. Every function here Invokes ActionScript, so call them only from
// a UI task or from BookMenu::ProcessMessage - never from inside a Scaleform native callback.
// The AS side lives in swf/src/BookMenu.as.

#include "core/BookModel.h"

namespace game::Flash
{
    // book.swf movie of the open Book Menu, or nullptr.
    RE::GFxMovieView* BookMovie();

    // Measurer backed by BookMenu.MeasurePage (hidden reference text field = exact vanilla layout).
    core::Measurer MakeMeasurer(RE::GFxMovieView* a_movie);

    // Book pulls GetSlotText(i) for the 4 render-target slots.
    void RefreshSlots(RE::GFxMovieView* a_movie);

    // Makes slot a_slot an input field with the caret at a_caretChars (Flash characters).
    bool BeginEdit(RE::GFxMovieView* a_movie, std::size_t a_slot, std::size_t a_caretChars);

    // Turns the edit field back into a display field and returns its text.
    std::optional<std::u16string> EndEdit(RE::GFxMovieView* a_movie);

    // Inserts text at the caret of the edit field (replaces the selection).
    void InsertText(RE::GFxMovieView* a_movie, std::u16string_view a_text);

    // Caret movement / deletion inside the edit field (implemented in AS: BookMenu.EditKey).
    void EditKey(RE::GFxMovieView* a_movie, RE::GFxKey::Code a_key);

    // Raw input for the focused edit field.
    void SetFocus(RE::GFxMovieView* a_movie, bool a_focus);
    void SendKey(RE::GFxMovieView* a_movie, RE::GFxKey::Code a_key, bool a_down);
    void SendChar(RE::GFxMovieView* a_movie, std::uint32_t a_char);

    // GFxValue string (UTF-8 or wide) -> UTF-16.
    std::u16string ToU16(const RE::GFxValue& a_value);
}
