#pragma once

// Fill-in-the-blanks writing (docs/Design.md 10g): a page shows blanks ('_'), the player deciphers
// them. Used by the Transcription Framework, open to other uses. Pure C++, unit tested;
// engine/BookSession routes keys here while a fill-in is active and re-renders the page. The rules
// (decided with the user, 2026-12-12):
//   - typing fills the blank at the cursor and moves to the next unsolved blank (solved ones are
//     skipped); after the last one the cursor is past the end and further letters are ignored;
//     Backspace takes back the typed letter before the cursor, Delete the one at it; arrows / Home /
//     End move between unsolved blanks (typed letters stay)
//   - Enter submits everything typed (one attempt; the owner checks and pays for it):
//       right letters stay in ink, wrong ones vanish (Judge)
//       exactly one letter typed = a probe: the owner shows hints, every other place where that
//       letter appears, until the player types again (a memory game); more letters = writing, no hints
//       (an owner may also keep hints shown for good: KeepHints, an easier mode)
//   - given letters (Reveal, e.g. mastered ones) are solved from the start
//   - when every blank is solved, Enter means "done" (the owner finishes the puzzle)

#include "core/RichText.h"

#include <optional>
#include <vector>

namespace core
{
    enum class SlotState : std::uint8_t
    {
        kEmpty,
        kTyped,   // the current guess, not submitted yet
        kSolved,  // accepted or given
    };

    struct FillSlot
    {
        std::size_t position{ 0 };  // the blank's character in the page document
        char16_t    letter{ 0 };
        SlotState   state{ SlotState::kEmpty };
    };

    struct FillGuess
    {
        std::size_t slot{ 0 };
        char16_t    letter{ 0 };
    };

    class FillIn
    {
    public:
        static constexpr char16_t kBlank = u'_';

        FillIn() = default;
        explicit FillIn(std::vector<std::size_t> a_positions);

        // Every '_' in a_text[a_from, a_to) is a blank.
        static FillIn FromBlanks(std::u16string_view a_text, std::size_t a_from, std::size_t a_to);

        [[nodiscard]] bool                         Empty() const noexcept { return _slots.empty(); }
        [[nodiscard]] const std::vector<FillSlot>& Slots() const noexcept { return _slots; }
        [[nodiscard]] std::size_t                  Cursor() const noexcept { return _cursor; }  // == Slots().size(): past the end
        [[nodiscard]] bool                         Complete() const;  // every blank solved

        void Reveal(std::size_t a_slot, char16_t a_letter);  // a given letter: solved

        // --- the player ---
        bool Type(char16_t a_letter);  // false: nothing to type into (past the end / complete)
        void Backspace();              // the typed letter before the cursor (or at it, past the end)
        void Delete();                 // the typed letter at the cursor
        void Move(int a_direction);    // -1 / +1: previous / next unsolved blank
        void Home();
        void End();
        void SetCursor(std::size_t a_slot);
        [[nodiscard]] bool PastEnd() const noexcept { return _cursor >= _slots.size(); }

        // --- the owner, on Enter ---
        // Everything typed and not yet judged, in order. One guess = a probe (show hints).
        [[nodiscard]] std::vector<FillGuess> Typed() const;
        // a_right[i] for Typed()[i]: right letters are solved, wrong ones vanish. The cursor goes to
        // the first unsolved blank.
        void Judge(const std::vector<bool>& a_right);
        // Temporary letters in other unsolved blanks; cleared by the next Type.
        void ShowHints(std::vector<FillGuess> a_hints);
        void ClearHints() { _hints.clear(); }
        // Letters that stay shown in unsolved blanks (until solved; typing over one shows the guess):
        // easy mode, a found letter's other places. Added to the ones already kept.
        void KeepHints(const std::vector<FillGuess>& a_hints);
        [[nodiscard]] const std::vector<FillGuess>& KeptHints() const noexcept { return _kept; }
        [[nodiscard]] const std::vector<FillGuess>& Hints() const noexcept { return _hints; }

        // Writes the blanks into a_doc: solved letters in a_solved style, the typed guess and the
        // cursor's blank in a_cursor style, hints in a_hint style, '_' for the rest. Lengths never change.
        void Render(RichText& a_doc, const CharStyle& a_solved, const CharStyle& a_cursor, const CharStyle& a_hint, bool a_showCursor) const;

    private:
        [[nodiscard]] bool Open(std::size_t a_slot) const { return a_slot < _slots.size() && _slots[a_slot].state != SlotState::kSolved; }
        std::optional<std::size_t> NextOpen(std::size_t a_from, int a_direction) const;  // a_from itself excluded
        void                       Settle();  // cursor on an unsolved blank (or past the end after typing)
        void                       ToFirstOpen();

        std::vector<FillSlot>  _slots;
        std::vector<FillGuess> _hints;
        std::vector<FillGuess> _kept;
        std::size_t            _cursor{ 0 };
    };
}
