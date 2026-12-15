#pragma once

// DynamicBookFramework.ini (Data/SKSE/Plugins). Rewritten with all keys on every start, so new
// settings appear with their defaults and the player can edit any of them.

#include "core/Shortcut.h"

enum class EditCommand : std::uint8_t
{
    kSelectAll,
    kCopy,
    kCut,
    kPaste,
    kUndo,
    kRedo,
    kBold,
    kItalic,
    kUnderline,
    kScratch,   // cross out
    kBlackout,  // black out
    kToggleBookmark,  // also while reading
    kNextBookmark,    // also while reading
    kCount
};

struct Settings
{
    static Settings& Get()
    {
        static Settings instance;
        return instance;
    }

    void Load();
    void Save() const;       // writes every key to the ini (in-game settings menu)
    void ResetToDefaults();  // values only; call Save() to keep them

    [[nodiscard]] static const char* CommandName(EditCommand a_command);  // "Bold", "Undo"...
    // Commands that also work while reading (not writing).
    [[nodiscard]] static bool WorksWhileReading(EditCommand a_command)
    {
        return a_command == EditCommand::kToggleBookmark || a_command == EditCommand::kNextBookmark;
    }

    // The command bound to Ctrl(+Shift/Alt)+key, if any.
    [[nodiscard]] std::optional<EditCommand> CommandFor(const core::Shortcut& a_pressed) const;

    std::uint32_t editKey = 0x1C;  // DirectInput scan code that starts writing (0x1C = Enter)
    bool          hardcore = false;  // ink is permanent (docs/Design.md 10b)
    bool          inkAndQuill = false;  // writing needs an Inkwell and a Quill in the inventory
    int           loreBooks = 0;     // books that already have text: 0 editable, 1 add only, 2 read-only
    int           fontCopies = -1;   // bold/italic book font copies: -1 auto (not with font mods), 0 never, 1 always
    bool          mouse = true;      // click in the book to write there, drag to select
    bool          animations = true;        // reading/writing idles (Open Animation Replacer, docs/Design.md 10n)
    bool          debug = false;     // extra logging (every key, every page commit)

    std::array<core::Shortcut, static_cast<std::size_t>(EditCommand::kCount)> shortcuts{};
};
