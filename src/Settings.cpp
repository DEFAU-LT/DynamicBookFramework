#include "Settings.h"

#include "SimpleIni.h"
#include "Version.h"

namespace
{
    struct CommandInfo
    {
        EditCommand command;
        const char* key;          // ini key
        const char* name;         // shown in the in-game settings
        const char* defaultText;  // default shortcut
        const char* comment;
    };

    constexpr CommandInfo kCommands[] = {
        { EditCommand::kSelectAll, "sSelectAll", "Select all", "Ctrl+A", "; select the whole page" },
        { EditCommand::kCopy, "sCopy", "Copy", "Ctrl+C", nullptr },
        { EditCommand::kCut, "sCut", "Cut", "Ctrl+X", nullptr },
        { EditCommand::kPaste, "sPaste", "Paste", "Ctrl+V", nullptr },
        { EditCommand::kUndo, "sUndo", "Undo", "Ctrl+Z", nullptr },
        { EditCommand::kRedo, "sRedo", "Redo", "Ctrl+Y", nullptr },
        { EditCommand::kBold, "sBold", "Bold", "Ctrl+B", nullptr },
        { EditCommand::kItalic, "sItalic", "Italic", "Ctrl+I", nullptr },
        { EditCommand::kUnderline, "sUnderline", "Underline", "Ctrl+U", nullptr },
        { EditCommand::kScratch, "sScratch", "Cross out", "Ctrl+D", "; cross out with rough ink lines (toggle)" },
        { EditCommand::kBlackout, "sBlackout", "Black out", "Ctrl+Shift+D", "; black out with ink bars (toggle)" },
        { EditCommand::kToggleBookmark, "sToggleBookmark", "Bookmark", "Ctrl+M",
            "; bookmark on / off. Writing: exactly at the cursor. Reading: the open pages (top of the left page)" },
        { EditCommand::kNextBookmark, "sNextBookmark", "Next bookmark", "Ctrl+Shift+M",
            "; writing: the cursor jumps to the next bookmark. Reading: the book turns to it (after the last: the first)" },
    };

    const CommandInfo* Info(EditCommand a_command)
    {
        for (const auto& info : kCommands) {
            if (info.command == a_command) {
                return &info;
            }
        }
        return nullptr;
    }

    std::string IniPath() { return std::format("Data/SKSE/Plugins/{}.ini", Version::PROJECT); }
}

void Settings::Load()
{
    CSimpleIniA ini;
    ini.SetUnicode();
    ini.LoadFile(IniPath().c_str());

    editKey = static_cast<std::uint32_t>(ini.GetLongValue("General", "iEditKey", static_cast<long>(editKey)));
    hardcore = ini.GetBoolValue("General", "bHardcore", hardcore);
    inkAndQuill = ini.GetBoolValue("General", "bInkAndQuill", inkAndQuill);
    loreBooks = std::clamp(static_cast<int>(ini.GetLongValue("General", "iLoreBooks", loreBooks)), 0, 2);
    fontCopies = std::clamp(static_cast<int>(ini.GetLongValue("General", "iBoldItalicFonts", fontCopies)), -1, 1);
    mouse = ini.GetBoolValue("General", "bMouse", mouse);
    animations = ini.GetBoolValue("Animations", "bEnabled", animations);
    debug = ini.GetBoolValue("General", "bDebug", debug);

    for (const auto& info : kCommands) {
        auto&       slot = shortcuts[static_cast<std::size_t>(info.command)];
        const char* text = ini.GetValue("Shortcuts", info.key, info.defaultText);
        if (const auto parsed = core::ParseShortcut(text)) {
            slot = *parsed;
        } else {
            logger::warn("Settings: [Shortcuts] {} = '{}' is not a valid shortcut (needs Ctrl, e.g. Ctrl+Shift+B); using {}", info.key, text,
                info.defaultText);
            slot = *core::ParseShortcut(info.defaultText);
        }
    }

    Save();  // new keys appear with their defaults, obsolete ones disappear
    logger::info("Settings: iEditKey=0x{:X} bHardcore={} iLoreBooks={} iBoldItalicFonts={} bMouse={} bDebug={}", editKey, hardcore, loreBooks,
        fontCopies, mouse, debug);
}

void Settings::Save() const
{
    const auto path = IniPath();
    CSimpleIniA ini;
    ini.SetUnicode();
    ini.LoadFile(path.c_str());

    ini.Delete("General", "iHotkey");
    ini.SetLongValue("General", "iEditKey", static_cast<long>(editKey), "; DirectInput scan code that starts typing in an open book (28 = 0x1C = Enter)", true);
    ini.SetBoolValue("General", "bHardcore", hardcore,
        "; hardcore writing: ink is permanent. No Backspace/Delete/Cut/Undo, new text only after the last written character.\n"
        "; Formatting (bold, scratch out...) still works. Loading an earlier save is the only undo.");
    ini.SetBoolValue("General", "bInkAndQuill", inkAndQuill, "; writing in a book or on a note needs an Inkwell and a Quill in your inventory (not used up)");
    ini.SetLongValue("General", "iLoreBooks", loreBooks,
        "; books that already have text when you find them (lore books, notes, letters). Blank books are always editable.\n"
        "; 0 = fully editable\n"
        "; 1 = add only: the original text is locked; write after it, and format or scratch it out\n"
        "; 2 = read-only\n"
        "; Other mods can override this for single books. Works together with bHardcore.",
        false, true);
    ini.SetLongValue("General", "iBoldItalicFonts", fontCopies,
        "; bold / italic in books uses our copies of the vanilla book fonts.\n"
        "; -1 = automatic: not when a font mod replaced the book font (then bold/italic stay in that font)\n"
        ";  0 = never, 1 = always",
        false, true);
    ini.SetBoolValue("General", "bMouse", mouse, "; mouse in books: click to write there, drag to select, double-click a word (pages turn with the keys)");
    ini.SetBoolValue("General", "bDebug", debug, "; extra logging");
    ini.SetBoolValue("Animations", "bEnabled", animations,
        "; your character reads or writes (standing or sitting) while a book is open; needs Open Animation Replacer, and Skyrim Souls RE (or another unpaused-menus mod) to be seen");

    bool first = true;
    for (const auto& info : kCommands) {
        const auto text = core::ToString(shortcuts[static_cast<std::size_t>(info.command)]);
        const auto comment = first ? std::string("; Ctrl plus a letter or digit, optionally Shift/Alt (Ctrl+Shift+B). The letter is the one\n"
                                                 "; your keyboard layout types, so Ctrl+Z is the Z key on AZERTY too.") +
                                         (info.comment ? std::string("\n") + info.comment : "") :
                                     std::string(info.comment ? info.comment : "");
        ini.SetValue("Shortcuts", info.key, text.c_str(), comment.empty() ? nullptr : comment.c_str(), true);
        first = false;
    }
    if (ini.SaveFile(path.c_str()) < 0) {
        logger::warn("Settings: could not write {}", path);
    }
}

void Settings::ResetToDefaults()
{
    const Settings defaults{};
    editKey = defaults.editKey;
    hardcore = defaults.hardcore;
    inkAndQuill = defaults.inkAndQuill;
    loreBooks = defaults.loreBooks;
    fontCopies = defaults.fontCopies;
    mouse = defaults.mouse;
    animations = defaults.animations;
    debug = defaults.debug;
    for (const auto& info : kCommands) {
        shortcuts[static_cast<std::size_t>(info.command)] = *core::ParseShortcut(info.defaultText);
    }
}

const char* Settings::CommandName(EditCommand a_command)
{
    const auto* info = Info(a_command);
    return info ? info->name : "?";
}

std::optional<EditCommand> Settings::CommandFor(const core::Shortcut& a_pressed) const
{
    for (std::size_t i = 0; i < shortcuts.size(); ++i) {
        if (shortcuts[i] == a_pressed) {
            return static_cast<EditCommand>(i);
        }
    }
    return std::nullopt;
}
