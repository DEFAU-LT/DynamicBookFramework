#pragma once

// Optional ([General] bInkAndQuill): writing in a book or on a note needs an Inkwell and a Quill
// (Skyrim.esm) in the player's inventory. They are not used up.

namespace engine::InkAndQuill
{
    // true when writing may start; otherwise tells the player what is missing and returns false.
    bool AllowWriting();
}
