#pragma once

// The only engine hook: BookMenu::ProcessMessage (vtable slot 4).
//   - while we capture input (editing + short grace), swallow key and user events so the
//     vanilla menu does not turn pages, take the book or close
//   - on hide, commit any edit and release text input

namespace game::BookMenuHook
{
    void Install();
}
