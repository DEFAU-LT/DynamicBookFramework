#include "core/FillIn.h"

#include <algorithm>

namespace core
{
    FillIn::FillIn(std::vector<std::size_t> a_positions)
    {
        std::ranges::sort(a_positions);
        for (const auto pos : a_positions) {
            _slots.push_back({ pos, 0, SlotState::kEmpty });
        }
    }

    FillIn FillIn::FromBlanks(std::u16string_view a_text, std::size_t a_from, std::size_t a_to)
    {
        std::vector<std::size_t> positions;
        for (std::size_t i = a_from; i < std::min(a_to, a_text.size()); ++i) {
            if (a_text[i] == kBlank) {
                positions.push_back(i);
            }
        }
        return FillIn(std::move(positions));
    }

    bool FillIn::Complete() const
    {
        return std::ranges::all_of(_slots, [](const FillSlot& s) { return s.state == SlotState::kSolved; });
    }

    std::optional<std::size_t> FillIn::NextOpen(std::size_t a_from, int a_direction) const
    {
        for (std::size_t i = std::min(a_from, _slots.size());;) {
            if (a_direction > 0) {
                if (++i >= _slots.size()) {
                    return std::nullopt;
                }
            } else {
                if (i == 0) {
                    return std::nullopt;
                }
                --i;
            }
            if (Open(i)) {
                return i;
            }
        }
    }

    void FillIn::ToFirstOpen()
    {
        _cursor = _slots.size();
        for (std::size_t i = 0; i < _slots.size(); ++i) {
            if (Open(i)) {
                _cursor = i;
                return;
            }
        }
    }

    void FillIn::Settle()
    {
        if (Open(_cursor) || PastEnd()) {
            return;
        }
        if (auto next = NextOpen(_cursor, +1)) {
            _cursor = *next;
        } else {
            ToFirstOpen();
        }
    }

    void FillIn::Reveal(std::size_t a_slot, char16_t a_letter)
    {
        if (a_slot < _slots.size()) {
            _slots[a_slot] = { _slots[a_slot].position, a_letter, SlotState::kSolved };
            Settle();
        }
    }

    bool FillIn::Type(char16_t a_letter)
    {
        Settle();
        if (!Open(_cursor)) {
            return false;  // past the end, or complete
        }
        _hints.clear();  // hints last until the next letter
        _slots[_cursor].letter = a_letter;
        _slots[_cursor].state = SlotState::kTyped;
        const auto next = NextOpen(_cursor, +1);
        _cursor = next ? *next : _slots.size();
        return true;
    }

    void FillIn::Backspace()
    {
        // the typed letter before the cursor (past the end: the last unsolved blank)
        if (auto prev = NextOpen(_cursor, -1)) {
            _cursor = *prev;
            if (_slots[_cursor].state == SlotState::kTyped) {
                _slots[_cursor] = { _slots[_cursor].position, 0, SlotState::kEmpty };
            }
        }
    }

    void FillIn::Delete()
    {
        if (Open(_cursor) && _slots[_cursor].state == SlotState::kTyped) {
            _slots[_cursor] = { _slots[_cursor].position, 0, SlotState::kEmpty };
        }
    }

    void FillIn::Move(int a_direction)
    {
        if (auto next = NextOpen(_cursor, a_direction)) {
            _cursor = *next;
        } else if (a_direction > 0 && !PastEnd()) {
            _cursor = _slots.size();
        }
    }

    void FillIn::Home()
    {
        ToFirstOpen();
    }

    void FillIn::End()
    {
        _cursor = _slots.size();  // past the last blank: Backspace takes back from the end
    }

    void FillIn::SetCursor(std::size_t a_slot)
    {
        if (Open(a_slot)) {
            _cursor = a_slot;
        }
    }

    std::vector<FillGuess> FillIn::Typed() const
    {
        std::vector<FillGuess> out;
        for (std::size_t i = 0; i < _slots.size(); ++i) {
            if (_slots[i].state == SlotState::kTyped) {
                out.push_back({ i, _slots[i].letter });
            }
        }
        return out;
    }

    void FillIn::Judge(const std::vector<bool>& a_right)
    {
        const auto typed = Typed();
        for (std::size_t i = 0; i < typed.size(); ++i) {
            auto& slot = _slots[typed[i].slot];
            if (i < a_right.size() && a_right[i]) {
                slot.state = SlotState::kSolved;
            } else {
                slot = { slot.position, 0, SlotState::kEmpty };  // nothing remains of a wrong letter
            }
        }
        ToFirstOpen();
    }

    void FillIn::ShowHints(std::vector<FillGuess> a_hints)
    {
        std::erase_if(a_hints, [this](const FillGuess& h) { return h.slot >= _slots.size() || _slots[h.slot].state != SlotState::kEmpty; });
        _hints = std::move(a_hints);
    }

    void FillIn::KeepHints(const std::vector<FillGuess>& a_hints)
    {
        for (const auto& h : a_hints) {
            if (h.slot >= _slots.size() || _slots[h.slot].state == SlotState::kSolved) {
                continue;
            }
            if (auto it = std::ranges::find(_kept, h.slot, &FillGuess::slot); it != _kept.end()) {
                it->letter = h.letter;
            } else {
                _kept.push_back(h);
            }
        }
    }

    void FillIn::Render(RichText& a_doc, const CharStyle& a_solved, const CharStyle& a_cursor, const CharStyle& a_hint, bool a_showCursor) const
    {
        const auto solvedStyle = a_doc.Intern(a_solved);
        const auto cursorStyle = a_doc.Intern(a_cursor);
        const auto hintStyle = a_doc.Intern(a_hint);
        for (std::size_t i = 0; i < _slots.size(); ++i) {
            const auto& slot = _slots[i];
            if (slot.position >= a_doc.Size()) {
                continue;
            }
            char16_t      c = kBlank;
            std::uint32_t style = solvedStyle;
            if (slot.state != SlotState::kEmpty) {
                c = slot.letter;
                style = slot.state == SlotState::kTyped ? cursorStyle : solvedStyle;
            } else if (const auto hint = std::ranges::find(_hints, i, &FillGuess::slot); hint != _hints.end()) {
                c = hint->letter;
                style = hintStyle;
            } else if (const auto kept = std::ranges::find(_kept, i, &FillGuess::slot); kept != _kept.end()) {
                c = kept->letter;
                style = hintStyle;
            } else if (a_showCursor && i == _cursor) {
                style = cursorStyle;
            }
            a_doc.text[slot.position] = c;
            a_doc.attrs[slot.position] = style;
        }
    }
}
