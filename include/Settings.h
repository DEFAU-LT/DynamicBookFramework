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
    int           loreBooks = 0;     // books that already have text: 0 editable, 1 add only, 2 read-only
    int           fontCopies = -1;   // bold/italic book font copies: -1 auto (not with font mods), 0 never, 1 always
    bool          mouse = true;      // click in the book to write there, drag to select
    // a note laid on the right page (API ShowPageNote): fine-tuning on top of the measured page
    std::array<float, 3> noteOffset{ 0.0f, 1.35f, 0.0f };  // world units: left(-)/right, away(-)/toward the camera, down/up
    std::array<float, 3> noteLeftOffset{ 0.0f, 4.3f, 0.0f };  // the same for a note on the left page (book notes): inward(-)/outward, ...
    float                noteBrowseLift = 1.5f;           // browsing: the note coming lies this much toward the camera over the one there
    float                noteScale = 1.26f;               // times the size that fits the page
    float                noteTilt = 53.3f;                 // degrees the note leans back, like the page
    float                noteTurn = 180.0f;               // degrees it is turned on the page (the note model faces the other way)
    float                noteSlideSeconds = 0.7f;         // the note swinging on or off the page
    float                noteCloseSeconds = 0.7f;         // swinging away while the book closes
    bool          notesUsePaper = true;     // a new note about a book uses up a Roll of Paper (off: one roll is enough)
    bool          animations = true;        // reading/writing idles (Open Animation Replacer, docs/Design.md 10n)
    bool          debug = false;     // extra logging (every key, every page commit)

    std::array<core::Shortcut, static_cast<std::size_t>(EditCommand::kCount)> shortcuts{};
};
