#pragma once

// The engine hooks: BookMenu::ProcessMessage (vtable slot 4) and AdvanceMovie (slot 5, per frame).
//   - while we capture input (editing + short grace), swallow key and user events so the
//     vanilla menu does not turn pages, take the book or close
//   - on hide, commit any edit and release text input
//   - every frame: BookSession::Tick (retries a page turn that the animation ignored)

namespace engine::BookMenuHook
{
    void Install();
}
