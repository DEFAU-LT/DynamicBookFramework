#pragma once

// The Book Menu's 3D book (research for mouse support, docs/Design.md 10i). The pages are render
// targets drawn on the book model (Book01.nif or the book's own model), which sits in the UI 3D scene
// in front of the UI camera (UIRenderManager::camera). A screen point becomes a ray through that
// camera (NiCamera::WindowPointToRay, what the game uses to place the book); intersected with the page
// geometry it gives a point on the page texture, then a character (TextField.getCharIndexAtPoint).

namespace engine::BookScene
{
    // What is under a screen point: which page and where on its render target.
    struct PageHit
    {
        int   side{ 0 };             // 0 left page, 1 right page
        float u{ 0 }, v{ 0 };        // 0..1 across the page's render target
        bool  inText{ false };       // inside the text area the game measured (PageText's UVs)
        float fx{ 0 }, fy{ 0 };      // the same point across that text area: 0..1 = the text field
    };
    // a_x, a_y: 0..1 from the screen's top left. Only the side of each page that shows its text
    // unmirrored counts (the pages are double sided). Main thread, Book Menu open.
    std::optional<PageHit> Pick(float a_x, float a_y);

    // The mouse cursor as 0..1 from the screen's top left.
    std::optional<std::pair<float, float>> Cursor();
}
