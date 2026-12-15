#pragma once

// Black page diagnostic (bDebug only, AE): why some tomes' right page image comes out black under the
// Mage Script cipher (Bound Sword) while others are fine (Magelight). About 1.5 s after a book opens
// (and after a note is laid on it), one frame is recorded in the log:
//   1. the book model's pages: material, page image, shader and alpha flags, UV transform;
//   2. inside BookMenu::RenderPagesToTargets (AE 51052): the Direct3D state right before and right after
//      each page's paper is copied into its image (the call at +0x6C), and a few pixels of that image
//      just after the paper landed;
//   3. a few pixels of every page image after the whole frame (paper + text).
// docs/Design.md 10l.
namespace engine::PageDiagnostics
{
    void Install();                      // at plugin load (SE / AE, not VR): the paper-copy hook, also the fix (see CopyPaper)
    void ArmSoon();                      // record a frame shortly (a book opened, a note laid)
    void BeginFrame(RE::BookMenu* a_menu);  // PreDisplay, before the game draws the pages
    void EndFrame();                     // PreDisplay, after
}
