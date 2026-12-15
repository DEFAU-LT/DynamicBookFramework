#pragma once

#include <functional>

// A note model laid on the open book's right page (API v3 ShowPageNote), e.g. the Transcription
// Framework's codex: a clone of a vanilla note NIF attached under the book model in the book
// menu's 3D scene, its 'PageText' surface showing a texture of ours. It slides on and off the page
// (AdvanceMovie). Placed from the right page's corners relative to the book, then the player's
// fine-tuning (Settings: note offset, size, tilt, turn) applied live. Docs/Design.md 10k.
namespace engine::NoteOverlay
{
    enum class Side
    {
        kLeft,
        kRight
    };
    inline constexpr int kRightPageImage = 0x6A;  // the right page's image (the codex draws there)

    // main/UI thread, a book open. a_paper: the page image its paper shows (0x69 + a slot): the right
    // page's (API ShowPageNote: what is drawn on the right page), or, a_ownImage, a spare slot's that
    // holds the note's own text (BookNotes).
    bool Show(std::string_view a_model, Side a_side = Side::kRight, int a_paper = kRightPageImage, bool a_ownImage = false);
    // Another note laid over the one there (BookNotes browsing): it swings in on top while the old one
    // lies still, each showing its own page image; once it has landed the old one goes (a_onUnderGone).
    bool ShowOnTop(std::string_view a_model, Side a_side, int a_paper);
    void SetOnUnderGone(std::function<void()> a_callback);
    void DropUnder();  // the one under goes now (a_onUnderGone)
    // a note shows this page image (its own, a spare slot's): the book's page that has it shows paper only
    [[nodiscard]] bool ShowsOwnImage(std::int32_t a_image);
    [[nodiscard]] bool CoversRightPageImage();  // present and showing the right page's image (ShowPageNote)
    bool Hide(bool a_quick = false);  // slides away, then detached (quick: the book is closing); the one under goes at once
    [[nodiscard]] bool IsShown();
    // a note still sliding onto the page or swinging in over another (BookNotes waits before the next)
    [[nodiscard]] bool IsSettling();
    [[nodiscard]] bool IsPresent();  // shown or still leaving
    // A page picture hidden while the note is there stays drawn (the note shows it) until the note has
    // left; then it is hidden (a_slot -1: all). Showing the note again keeps it.
    void HidePictureWhenGone(int a_slot);
    void Tick(float a_seconds);  // every frame while a book is open
    void Reset();                // the book closed: forget it (it goes with the book model)

    // The open pose: our copy of a note has no animation and would stay folded. When a note is read
    // and has finished opening, its bones' places are recorded (and kept in a file); the copy laid
    // on a page takes them.
    void CapturePose(RE::NiAVObject* a_note);
}
