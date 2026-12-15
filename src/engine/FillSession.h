#pragma once

// Fill-in-the-blanks on the open book (docs/Design.md 10g). An owner (the Transcription Framework,
// through the API) shows a page with blanks; while it is active the player's keys go to the blanks
// (core::FillIn) instead of normal writing, the page is redrawn after every change, and Enter sends
// an event for the owner to judge the guess. What is shown is never saved into the book; the owner
// decides at the end whether a final page is kept (stored as the book's text).
//
// Main thread only (UI tasks, input tasks, API calls from the owner's event listener).

#include "core/FillIn.h"

namespace engine::FillSession
{
    [[nodiscard]] bool       IsActive();  // any thread
    [[nodiscard]] RE::FormID Book();

    // Shows a_html (blanks are '_') on the open book a_book. Typed and given letters are drawn in
    // a_letterFont (e.g. "$HandwrittenFont"; empty: the blank's own font). false: a_book is not open
    // or the page has no blanks.
    bool Begin(RE::FormID a_book, std::u16string_view a_html, std::u16string_view a_letterFont);
    // Ends the fill-in: a_keep (html) becomes the book's stored text, or nullopt: the book shows its
    // own text again.
    bool Finish(std::optional<std::u16string_view> a_keep);

    // --- the owner ---
    [[nodiscard]] std::size_t            SlotCount();
    [[nodiscard]] bool                   Complete();
    [[nodiscard]] std::vector<core::FillGuess> Typed();
    bool Reveal(std::size_t a_slot, char16_t a_letter);
    bool Judge(const std::vector<bool>& a_right);
    bool ShowHints(std::vector<core::FillGuess> a_hints);
    bool KeepHints(const std::vector<core::FillGuess>& a_hints);  // shown until solved

    // --- the player (input tasks) ---
    void Type(std::uint32_t a_char);  // letters are made upper case
    void Backspace();
    void Delete();
    void Move(int a_direction);
    void Home();
    void End();
    void ClickAt(std::size_t a_position);  // mouse: the blank at this position of the page gets the cursor
    void Enter();  // event kFillEnter (a guess to judge) or kFillDone (every blank solved)

    // --- the session ---
    void OnMenuClose();         // drops the fill-in (nothing is saved)
    void OnDocumentReplaced();  // the open book's text was replaced (API): the fill-in is over
}
