#pragma once

// Reading and writing animations (docs/Design.md 10n).
//
// DynamicBookFramework.esp holds one global, DBF_BookState (0x800): 0 no book, 1 reading (any
// book or note open), 2 writing. The Open Animation Replacer configs that come with the mod
// (Meshes/.../OpenAnimationReplacer/DynamicBookFramework) compare it to swap the player's idle,
// standing or sitting. Without OAR nothing reads the global and books work the same.
//
// The clips carry no props, so the vanilla book, ledger and quill (anim objects) are attached to the
// player's hands here while a book is open (only with OAR loaded).
//
// The vanilla Book Menu pauses the game, which also freezes the player: the animations are seen
// with a mod that unpauses it (Skyrim Souls RE).

namespace engine::BookAnimations
{
    void Install();               // kDataLoaded: finds the global
    void Update(bool a_writing);  // every frame while a book is open
    void Clear();                 // the book closes, a game loads
}
