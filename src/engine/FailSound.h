#pragma once

// The sound of something that will not work (no inkwell, a read-only book, hardcore Backspace...):
// vanilla's UIActivateFail, the click of activating what cannot be used. Any thread; queued to the
// main thread, at most one every 0.4 s (a held or repeated key plays it once).

namespace engine::FailSound
{
    void Play();
}
