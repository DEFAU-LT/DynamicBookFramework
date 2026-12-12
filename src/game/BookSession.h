#pragma once

// State of the currently open book: the model, the edit state, and the glue between
// book.swf (Scaleform natives), the Book Menu hook and the edit input sink.
//
// Threading: everything runs on the game's main thread (UI tasks, menu messages, Scaleform
// natives, input dispatch). The mutex only guards against surprises; it is recursive because
// C++ -> AS -> C++ (RefreshSlots -> GetSlotText) re-enters on the same thread.

#include "core/BookModel.h"

namespace game
{
    class BookSession
    {
    public:
        static BookSession& Get()
        {
            static BookSession instance;
            return instance;
        }

        // --- called from book.swf (Scaleform natives; must not Invoke AS) ---------------
        void           OnBookOpen(std::u16string_view a_html, bool a_isNote);
        std::u16string GetSlotText(std::size_t a_slot);
        bool           TurnPage(int a_delta);
        void           PrepForClose();

        // --- called from the menu hook / UI tasks (may Invoke AS) --------------------------
        void BeginEdit();
        void EndEdit();
        void OnMenuClose();

        // --- called from the input sink ----------------------------------------------------
        // True while editing and for a short grace period after it: the Book Menu must not
        // see keys or user events (Enter would take the book, Esc would close it).
        [[nodiscard]] bool IsCapturingInput() const;
        [[nodiscard]] bool IsEditing() const { return _editing.load(); }
        [[nodiscard]] bool IsOpen() const { return _open.load(); }
        void               RequestBeginEdit();  // input thread -> UI task
        void               RequestEndEdit();

    private:
        BookSession() = default;

        void PaginateAll();  // UI task
        void CaptureFor(std::chrono::milliseconds a_grace);

        mutable std::recursive_mutex _lock;
        std::atomic<bool>            _open{ false };
        std::atomic<bool>            _editing{ false };
        std::atomic<std::int64_t>    _captureUntil{ 0 };  // steady_clock ticks

        core::BookModel _model;
        RE::FormID      _bookID{ 0 };
        std::size_t     _editPage{ 0 };
        bool            _textInput{ false };  // ControlMap::AllowTextInput(true) is active

        // Edited text per book for this game session (not saved yet - cosave comes next).
        std::unordered_map<RE::FormID, std::u16string> _edited;
    };
}
