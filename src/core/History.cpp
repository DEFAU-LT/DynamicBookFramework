#include "core/History.h"

namespace core
{
    void History::Push(HistoryEntry a_entry)
    {
        if (!_undo.empty() && _undo.back().doc.SameContent(a_entry.doc)) {
            _undo.back().caret = a_entry.caret;
        } else {
            _undo.push_back(std::move(a_entry));
            while (_undo.size() > _limit) {
                _undo.pop_front();
            }
        }
        _redo.clear();
    }

    std::optional<HistoryEntry> History::Undo(HistoryEntry a_current)
    {
        // skip states that look exactly like now (a checkpoint taken just before nothing changed)
        while (!_undo.empty() && _undo.back().doc.SameContent(a_current.doc)) {
            _undo.pop_back();
        }
        if (_undo.empty()) {
            return std::nullopt;
        }
        auto entry = std::move(_undo.back());
        _undo.pop_back();
        _redo.push_back(std::move(a_current));
        return entry;
    }

    std::optional<HistoryEntry> History::Redo(HistoryEntry a_current)
    {
        if (_redo.empty()) {
            return std::nullopt;
        }
        auto entry = std::move(_redo.back());
        _redo.pop_back();
        _undo.push_back(std::move(a_current));
        return entry;
    }
}
