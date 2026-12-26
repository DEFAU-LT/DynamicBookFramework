#pragma once

#include "DynamicBookFrameworkAPI.h"
#include "core/RichText.h"

#include <optional>
#include <string>

// Book menu add-ons (docs/SideNotes.md): code that lays things on the open book (Side Notes: notes and
// codices on any book) gets the book menu's events and input through this interface, and the
// framework's services through its API. The framework calls the registered add-ons; it does not know
// what they are. Phase 1: the notes (engine/BookNotes, NoteOverlay) are the one add-on, registered from
// inside; phase 2 moves them to their own plugin, registered through the API (v8).
namespace engine::Addons
{
    class IBookAddon
    {
    public:
        virtual ~IBookAddon() = default;

        // the open book (main thread)
        virtual void OnBookClosing() {}  // its first kHide, while it can still redraw its pages
        virtual void OnBookClosed() {}   // the session closed
        virtual void OnMenuGone() {}     // the menu is removed (closeMenu or forced): what hangs on its model goes
        virtual void OnClosingSwing() {}  // the session closes: what lies on the book swings away
        virtual void OnPageTurn() {}     // the spread changes: a spare page image is needed for the turn
        virtual void OnFrame(float) {}   // every frame of the open book (AdvanceMovie)
        virtual void OnNoteRead(RE::NiAVObject*) {}  // a vanilla note has opened (its pose)

        // input
        virtual bool OnMouse(bool, bool) { return false; }  // input thread: (right button, Shift) pressed: taken?
        virtual bool TakesClick() { return false; }         // main thread: a plain click on the book: taken (sends it away)?
        virtual bool TakesKey(RE::InputEvent*) { return false; }  // input thread: keys go to the add-on (its edit), even on a puzzle

        // page images
        [[nodiscard]] virtual std::optional<std::u16string> SlotText(std::size_t) { return std::nullopt; }  // a slot it draws
        // this book page ('Base Page1-4', a_page 0-3) shows paper while the add-on shows its image
        [[nodiscard]] virtual bool CoversPage(int /*a_page*/, int /*a_image*/, int /*a_renderTargets*/) { return false; }

        // writing on what it shows (the framework's editor: keys, formats, undo, copy/paste)
        [[nodiscard]] virtual bool WantsWriting() { return false; }  // Enter (no caret asked): it takes the writing
        virtual bool StartWriting() { return false; }                // its edit begun (false: nothing to write on)
        virtual void StopWriting() {}
        virtual void OnOverflow() {}  // its text no longer fits
        virtual void RestoreDraft(const core::RichText&, std::size_t) {}  // undo / redo
        [[nodiscard]] virtual bool IsWriting() { return false; }  // any thread

        // codices (API SetBookCodex*): true, taken
        virtual bool SetCodex(const char*, const char*, const char*, float, float, const DBF_API::PictureLayer*, std::int32_t,
            const DBF_API::PageMark2*, std::int32_t, const char* const*, std::int32_t, std::uint32_t, bool)
        {
            return false;
        }
        virtual void RemoveCodex(const char*) {}
    };

    void Register(IBookAddon* a_addon);  // kept for the session (plugins: at kPostLoad)

    // the framework's calls, to every add-on (the first that takes it, for questions)
    void OnBookClosing();
    void OnBookClosed();
    void OnMenuGone();
    void OnClosingSwing();
    void OnPageTurn();
    void OnFrame(float a_seconds);
    void OnNoteRead(RE::NiAVObject* a_note);
    bool OnMouse(bool a_right, bool a_shift);
    bool TakesClick();
    bool TakesKey(RE::InputEvent* a_event);
    [[nodiscard]] std::optional<std::u16string> SlotText(std::size_t a_slot);
    [[nodiscard]] bool                          CoversPage(int a_page, int a_image, int a_renderTargets);

    // writing: the add-on that took it
    [[nodiscard]] bool WantsWriting();  // an add-on takes Enter's writing (what it shows lies on the book)
    bool StartWriting();  // the first that wants it, started (false: it has nothing to write on)
    void StopWriting();
    void OnOverflow();
    void RestoreDraft(const core::RichText& a_doc, std::size_t a_caret);
    [[nodiscard]] bool IsWriting();

    // codices: to the first add-on that takes them (false: none, e.g. Side Notes not installed)
    bool SetCodex(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height, const DBF_API::PictureLayer* a_layers,
        std::int32_t a_layerCount, const DBF_API::PageMark2* a_marks, std::int32_t a_count, const char* const* a_fonts, std::int32_t a_fontCount,
        std::uint32_t a_color, bool a_relevant);
    void RemoveCodex(const char* a_id);

    // API v9: an add-on's own interface on the book menu (any thread)
    void SetOverlayHitTest(DBF_API::OverlayHitTest a_test, void* a_user);
    [[nodiscard]] bool HasOverlay();
    [[nodiscard]] bool OverOverlay();  // the cursor is over it now
    void SetKeyCapture(bool a_capture);
    [[nodiscard]] bool KeyCaptured();
    void               SetWheelCapture(bool a_capture);  // the wheel turns no pages (an add-on uses it)
    [[nodiscard]] bool WheelCaptured();
}
