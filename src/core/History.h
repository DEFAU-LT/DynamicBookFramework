#pragma once

// Undo / redo for one open book: snapshots of the whole document plus the caret.
// Books are small (a long vanilla book is ~40 KB), so full snapshots are simple and safe.

#include "core/RichText.h"

#include <cstddef>
#include <deque>
#include <optional>
#include <vector>

namespace core
{
    struct HistoryEntry
    {
        RichText    doc;
        std::size_t caret{ 0 };
    };

    class History
    {
    public:
        explicit History(std::size_t a_limit = 100) :
            _limit(a_limit) {}

        void Clear()
        {
            _undo.clear();
            _redo.clear();
        }

        // Records the state before a change. Identical consecutive states are stored once.
        // A new change makes redo impossible.
        void Push(HistoryEntry a_entry);

        // a_current = the state right now; it becomes the redo (or undo) target.
        std::optional<HistoryEntry> Undo(HistoryEntry a_current);
        std::optional<HistoryEntry> Redo(HistoryEntry a_current);

        [[nodiscard]] bool CanUndo() const noexcept { return !_undo.empty(); }
        [[nodiscard]] bool CanRedo() const noexcept { return !_redo.empty(); }
        [[nodiscard]] std::size_t UndoSteps() const noexcept { return _undo.size(); }

    private:
        std::size_t               _limit;
        std::deque<HistoryEntry>  _undo;
        std::vector<HistoryEntry> _redo;
    };
}
