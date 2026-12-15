#include "features/SettingsMenu.h"

#include "Settings.h"
#include "engine/Books.h"
#include "engine/Migration.h"
#include "features/Hardcore.h"

// SKSEMenuFramework.h includes <windows.h>: keep it in this file only, after the game headers.
#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#    define NOMINMAX
#endif
#include <cfloat>  // FLT_MAX / FLT_MIN, used by the header

#include "../../external/SKSEMenuFramework/SKSEMenuFramework.h"

namespace features::SettingsMenu
{
    namespace
    {
        namespace ImGui = ImGuiMCP;

        constexpr ImGui::ImVec4 kRed{ 1.0f, 0.4f, 0.4f, 1.0f };
        constexpr ImGui::ImVec4 kYellow{ 1.0f, 0.85f, 0.3f, 1.0f };
        constexpr std::size_t   kCommandCount = static_cast<std::size_t>(EditCommand::kCount);

        std::atomic<bool>                                   g_capturingKey{ false };
        std::array<std::array<char, 32>, kCommandCount>     g_shortcutText{};
        std::array<bool, kCommandCount>                     g_shortcutInvalid{};
        SKSEMenuFramework::Model::InputEvent*               g_inputHook = nullptr;

        void FillShortcutText()
        {
            const auto& settings = Settings::Get();
            for (std::size_t i = 0; i < kCommandCount; ++i) {
                const auto text = core::ToString(settings.shortcuts[i]);
                std::snprintf(g_shortcutText[i].data(), g_shortcutText[i].size(), "%s", text.c_str());
                g_shortcutInvalid[i] = false;
            }
        }

        void Changed()
        {
            Settings::Get().Save();
        }

        // DirectInput scan codes -> names (keyboard keys a player would pick)
        std::string KeyName(std::uint32_t a_code)
        {
            static const std::unordered_map<std::uint32_t, const char*> names = {
                { 0x01, "Esc" }, { 0x0E, "Backspace" }, { 0x0F, "Tab" }, { 0x1C, "Enter" }, { 0x1D, "Left Ctrl" }, { 0x2A, "Left Shift" },
                { 0x36, "Right Shift" }, { 0x38, "Left Alt" }, { 0x39, "Space" }, { 0x3A, "Caps Lock" }, { 0x3B, "F1" }, { 0x3C, "F2" },
                { 0x3D, "F3" }, { 0x3E, "F4" }, { 0x3F, "F5" }, { 0x40, "F6" }, { 0x41, "F7" }, { 0x42, "F8" }, { 0x43, "F9" },
                { 0x44, "F10" }, { 0x57, "F11" }, { 0x58, "F12" }, { 0x9C, "Numpad Enter" }, { 0x9D, "Right Ctrl" }, { 0xB8, "Right Alt" },
                { 0xC7, "Home" }, { 0xC8, "Up" }, { 0xC9, "Page Up" }, { 0xCB, "Left" }, { 0xCD, "Right" }, { 0xCF, "End" },
                { 0xD0, "Down" }, { 0xD1, "Page Down" }, { 0xD2, "Insert" }, { 0xD3, "Delete" },
                // letter / digit keys by position (QWERTY names)
                { 0x02, "1" }, { 0x03, "2" }, { 0x04, "3" }, { 0x05, "4" }, { 0x06, "5" }, { 0x07, "6" }, { 0x08, "7" }, { 0x09, "8" },
                { 0x0A, "9" }, { 0x0B, "0" }, { 0x10, "Q" }, { 0x11, "W" }, { 0x12, "E" }, { 0x13, "R" }, { 0x14, "T" }, { 0x15, "Y" },
                { 0x16, "U" }, { 0x17, "I" }, { 0x18, "O" }, { 0x19, "P" }, { 0x1E, "A" }, { 0x1F, "S" }, { 0x20, "D" }, { 0x21, "F" },
                { 0x22, "G" }, { 0x23, "H" }, { 0x24, "J" }, { 0x25, "K" }, { 0x26, "L" }, { 0x2C, "Z" }, { 0x2D, "X" }, { 0x2E, "C" },
                { 0x2F, "V" }, { 0x30, "B" }, { 0x31, "N" }, { 0x32, "M" },
            };
            const auto it = names.find(a_code);
            return it != names.end() ? std::format("{} ({})", it->second, a_code) : std::format("Key {} (0x{:X})", a_code, a_code);
        }

        bool __stdcall OnInput(RE::InputEvent* a_event)
        {
            if (!g_capturingKey || !a_event || a_event->GetDevice() != RE::INPUT_DEVICE::kKeyboard) {
                return false;
            }
            const auto* button = a_event->AsButtonEvent();
            if (!button || !button->IsDown()) {
                return g_capturingKey.load();  // swallow the rest while waiting for a key
            }
            const auto code = button->GetIDCode();
            g_capturingKey = false;
            if (code != 0x01) {  // Esc cancels
                Settings::Get().editKey = code;
                Changed();
                logger::info("Settings menu: start writing key is now 0x{:X}", code);
            }
            return true;
        }

        void Tooltip(const char* a_text)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(?)");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", a_text);
            }
        }

        void __stdcall RenderWriting()
        {
            auto& settings = Settings::Get();

            ImGui::SeparatorText("Writing");

            ImGui::Text("Start writing key:");
            ImGui::SameLine();
            const std::string keyLabel = g_capturingKey ? std::string("Press a key... (Esc cancels)") : KeyName(settings.editKey);
            if (ImGui::Button((keyLabel + "##editKey").c_str())) {
                g_capturingKey = true;
            }
            Tooltip("Press this key in an open book to start typing on the page. Esc stops.");

            if (ImGui::Checkbox("Hardcore: permanent ink", &settings.hardcore)) {
                Hardcore::Apply();
                Changed();
            }
            Tooltip(
                "Ink dries at once: no Backspace, Delete, Cut or Undo, and new text only after the last written word.\n"
                "Bold, italic, crossing out and blacking out still work. Loading a save is the only undo.");

            static const char* const kLoreBooks[] = { "Editable", "Add only (original text locked)", "Read-only" };
            ImGui::SetNextItemWidth(320.0f);
            if (ImGui::Combo("Books that already have text", &settings.loreBooks, kLoreBooks, 3)) {
                Changed();
            }
            Tooltip(
                "Lore books, notes and letters you find. Blank books are always editable.\n"
                "Add only: you can write after the original text and format it, but not change it.\n"
                "Other mods can still set single books differently. Applies the next time a book is opened.");

            ImGui::SeparatorText("Fonts");
            static const char* const kFonts[] = { "Automatic", "Never", "Always" };
            int fontChoice = settings.fontCopies + 1;
            ImGui::SetNextItemWidth(320.0f);
            if (ImGui::Combo("Bold and italic letters", &fontChoice, kFonts, 3)) {
                settings.fontCopies = fontChoice - 1;
                Changed();
            }
            Tooltip(
                "Bold and italic use copies of the vanilla book fonts that come with this mod.\n"
                "Automatic: not when a font mod replaced the book font (bold and italic then stay in that font).");

            if (ImGui::Checkbox("Mouse", &settings.mouse)) {
                Changed();
            }
            Tooltip(
                "Click the text to write there, drag to select, double-click to select a word.\n"
                "Pages turn with the keys. Takes effect the next time a book opens.");

            ImGui::SeparatorText("Note laid on a book (e.g. a codex)");
            ImGui::TextDisabled("Moves live: lay a note on a book (the codex, or Shift+click), then adjust.");
            ImGui::SetNextItemWidth(320.0f);
            if (ImGui::DragFloat3("Left page note (outward, toward you, up)", settings.noteLeftOffset.data(), 0.05f, -20.0f, 20.0f, "%.2f")) {
                Changed();
            }
            Tooltip("Where a note on the left page (your notes on a book, Shift+Left click) sits.");
            ImGui::SetNextItemWidth(320.0f);
            if (ImGui::DragFloat3("Right page note (right, toward you, up)", settings.noteOffset.data(), 0.05f, -20.0f, 20.0f, "%.2f")) {
                Changed();
            }
            ImGui::SetNextItemWidth(320.0f);
            if (ImGui::SliderFloat("Browsing: over the note under it", &settings.noteBrowseLift, 0.0f, 10.0f, "%.2f")) {
                Changed();
            }
            Tooltip("While browsing (Shift+click with a note up), the next note swings in on top of the one there:\n"
                    "this is how much nearer to you it lies until the one under it is gone. Raise it if they clip.");
            ImGui::SetNextItemWidth(320.0f);
            if (ImGui::SliderFloat("Size", &settings.noteScale, 0.2f, 3.0f, "%.2f")) {
                Changed();
            }
            ImGui::SetNextItemWidth(320.0f);
            if (ImGui::SliderFloat("Lean back (degrees)", &settings.noteTilt, -60.0f, 60.0f, "%.1f")) {
                Changed();
            }
            ImGui::SetNextItemWidth(320.0f);
            if (ImGui::SliderFloat("Turn (degrees)", &settings.noteTurn, -180.0f, 180.0f, "%.1f")) {
                Changed();
            }
            ImGui::SetNextItemWidth(320.0f);
            if (ImGui::SliderFloat("Swing on/off (seconds)", &settings.noteSlideSeconds, 0.1f, 3.0f, "%.2f")) {
                Changed();
            }
            ImGui::SetNextItemWidth(320.0f);
            if (ImGui::SliderFloat("Swing away as the book closes (seconds)", &settings.noteCloseSeconds, 0.1f, 3.0f, "%.2f")) {
                Changed();
            }

            ImGui::SeparatorText("Notes on books");
            if (ImGui::Checkbox("Each new note uses up a roll of paper", &settings.notesUsePaper)) {
                Changed();
            }
            Tooltip(
                "Shift+Left / Shift+Right click in a book lays a note on it; Enter writes on it.\n"
                "Off: a single Roll of Paper in your pack is enough for any number of notes.");

            ImGui::SeparatorText("Animations");
            if (ImGui::Checkbox("Read and write in the world", &settings.animations)) {
                Changed();
            }
            Tooltip(
                "Your character holds a book while reading and writes in it while writing,\n"
                "standing or sitting. Needs Open Animation Replacer, and Skyrim Souls RE\n"
                "(or another mod that unpauses menus) to be seen: the book menu pauses the game.");

            ImGui::SeparatorText("Troubleshooting");
            if (ImGui::Checkbox("Extra logging", &settings.debug)) {
                Changed();
            }
            Tooltip("Writes every key and page change to DynamicBookFramework.log.");

            ImGui::Spacing();
            if (ImGui::Button("Reset all settings to defaults")) {
                settings.ResetToDefaults();
                Hardcore::Apply();
                FillShortcutText();
                Changed();
            }
            ImGui::TextDisabled("Changes apply at once and are saved to DynamicBookFramework.ini.");
        }

        // --- Create a book (for players without a journal add-on, and for testing) -------------
        struct BookChoice
        {
            RE::FormID  id;
            std::string name;
        };
        std::vector<BookChoice> g_lookChoices;
        int                     g_lookIndex = 0;
        std::array<char, 128>   g_newTitle{ "My Journal" };
        std::string             g_createStatus;

        void RefreshLookChoices()
        {
            g_lookChoices.clear();
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                for (const auto& [item, data] : player->GetInventory([](RE::TESBoundObject& a_item) { return a_item.GetFormType() == RE::FormType::Book; })) {
                    if (item && data.first > 0) {
                        const char* name = item->GetName();
                        g_lookChoices.push_back({ item->GetFormID(), std::format("{} ({:08X})", name && *name ? name : "?", item->GetFormID()) });
                    }
                }
            }
            std::ranges::sort(g_lookChoices, {}, &BookChoice::name);
            g_lookIndex = 0;
        }

        void __stdcall RenderCreate()
        {
            ImGui::TextWrapped(
                "Makes a new, empty book that belongs to this save game. It looks like a book you carry (model, weight, "
                "tome or note). Write in it like any other book.");
            ImGui::Spacing();
            ImGui::SetNextItemWidth(320.0f);
            ImGui::InputText("Title", g_newTitle.data(), g_newTitle.size());

            if (g_lookChoices.empty()) {
                RefreshLookChoices();
            }
            if (g_lookChoices.empty()) {
                ImGui::TextColored(kYellow, "Carry at least one book: the new book copies its look.");
            } else {
                g_lookIndex = std::clamp(g_lookIndex, 0, static_cast<int>(g_lookChoices.size()) - 1);
                ImGui::SetNextItemWidth(320.0f);
                if (ImGui::BeginCombo("Looks like", g_lookChoices[g_lookIndex].name.c_str())) {
                    for (int i = 0; i < static_cast<int>(g_lookChoices.size()); ++i) {
                        if (ImGui::Selectable(g_lookChoices[i].name.c_str(), i == g_lookIndex)) {
                            g_lookIndex = i;
                        }
                    }
                    ImGui::EndCombo();
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Refresh")) {
                RefreshLookChoices();
            }

            ImGui::BeginDisabled(g_lookChoices.empty() || g_newTitle[0] == '\0');
            if (ImGui::Button("Create and add to my inventory")) {
                const RE::FormID look = g_lookChoices[g_lookIndex].id;
                const std::string title = g_newTitle.data();
                g_createStatus = "Creating...";
                SKSE::GetTaskInterface()->AddTask([look, title] {
                    const auto id = engine::Books::CreateBook(look, title);
                    auto*      book = id ? RE::TESForm::LookupByID<RE::TESObjectBOOK>(id) : nullptr;
                    auto*      player = RE::PlayerCharacter::GetSingleton();
                    if (book && player) {
                        player->AddObjectToContainer(book, nullptr, 1, nullptr);
                        RE::SendHUDMessage::ShowInventoryChangeMessage(book, 1, true, true);  // as picking it up
                        RE::SendUIMessage::SendInventoryUpdateMessage(player, book);
                        g_createStatus = std::format("Created '{}' ({:08X}) and added it to your inventory.", title, id);
                    } else {
                        g_createStatus = "The book could not be created (see DynamicBookFramework.log).";
                    }
                });
            }
            ImGui::EndDisabled();
            if (!g_createStatus.empty()) {
                ImGui::TextDisabled("%s", g_createStatus.c_str());
            }
        }

        // --- 1.x books ---
        std::optional<engine::Migration::Scan> g_oldScan;
        int                                    g_oldSave = 0;
        bool                                   g_oldReplace = false;
        std::mutex                             g_oldLock;
        std::string                            g_oldStatus;  // g_oldLock

        void __stdcall RenderMigration()
        {
            ImGui::TextWrapped(
                "Brings the books you wrote with Dynamic Book Framework 1.x into this save. 1.x kept the text in files next to "
                "the plugin (SKSE/Plugins/DynamicBookFramework), with each save's entries apart; 2.0 keeps it in the save. "
                "Pick the 1.x save your story continues from: its text and bookmarks are imported into the books of the same name.");
            ImGui::Spacing();
            if (!g_oldScan || ImGui::Button("Look again")) {
                g_oldScan = engine::Migration::Look();
                g_oldSave = 0;
            }
            const auto& scan = *g_oldScan;
            if (!scan.found) {
                ImGui::TextColored(kYellow, "No 1.x files found (Data/SKSE/Plugins/DynamicBookFramework).");
                return;
            }
            ImGui::Text("%zu book(s) with a text file, %zu save(s) in the 1.x history.", scan.books, scan.saves.size());
            if (scan.books == 0) {
                return;
            }
            std::vector<std::string> names;
            names.reserve(scan.saves.size() + 1);
            for (const auto& save : scan.saves) {
                names.push_back(save.thisCharacter ? save.id + "  (this character)" : save.id);
            }
            names.push_back("None: only the text outside save entries");
            g_oldSave = std::clamp(g_oldSave, 0, static_cast<int>(names.size()) - 1);
            ImGui::SetNextItemWidth(520.0f);
            if (ImGui::BeginCombo("1.x save", names[g_oldSave].c_str())) {
                for (int i = 0; i < static_cast<int>(names.size()); ++i) {
                    if (ImGui::Selectable(names[i].c_str(), i == g_oldSave)) {
                        g_oldSave = i;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::Checkbox("Replace books already written in with 2.0", &g_oldReplace);
            if (ImGui::Button("Import into this save")) {
                const std::string id = g_oldSave < static_cast<int>(scan.saves.size()) ? scan.saves[g_oldSave].id : std::string();
                const bool        replace = g_oldReplace;
                {
                    std::scoped_lock lock(g_oldLock);
                    g_oldStatus = "Importing...";
                }
                SKSE::GetTaskInterface()->AddTask([id, replace] {
                    const auto  result = engine::Migration::Import(id, replace);
                    std::string status = std::format("{} book(s) imported, {} bookmark(s).", result.imported, result.bookmarks);
                    for (const auto& why : result.skipped) {
                        status += "\nSkipped " + why;
                    }
                    std::scoped_lock lock(g_oldLock);
                    g_oldStatus = std::move(status);
                });
            }
            std::scoped_lock lock(g_oldLock);
            if (!g_oldStatus.empty()) {
                ImGui::TextWrapped("%s", g_oldStatus.c_str());
            }
        }

        void __stdcall RenderShortcuts()
        {
            auto& settings = Settings::Get();
            ImGui::TextWrapped(
                "Ctrl plus a letter or digit, optionally with Shift or Alt, e.g. Ctrl+Shift+B. The letter is the one your keyboard "
                "types, so on AZERTY Ctrl+Z is the key labelled Z.");
            ImGui::Spacing();

            for (std::size_t i = 0; i < kCommandCount; ++i) {
                const auto command = static_cast<EditCommand>(i);
                ImGui::PushID(static_cast<int>(i));
                ImGui::Text("%s", Settings::CommandName(command));
                ImGui::SameLine(160.0f);
                ImGui::SetNextItemWidth(160.0f);
                if (ImGui::InputText("##shortcut", g_shortcutText[i].data(), g_shortcutText[i].size())) {
                    if (const auto parsed = core::ParseShortcut(g_shortcutText[i].data())) {
                        settings.shortcuts[i] = *parsed;
                        g_shortcutInvalid[i] = false;
                        Changed();
                    } else {
                        g_shortcutInvalid[i] = true;
                    }
                }
                if (g_shortcutInvalid[i]) {
                    ImGui::SameLine();
                    ImGui::TextColored(kRed, "not a shortcut (kept %s)", core::ToString(settings.shortcuts[i]).c_str());
                } else {
                    for (std::size_t j = 0; j < kCommandCount; ++j) {
                        if (j != i && settings.shortcuts[j] == settings.shortcuts[i]) {
                            ImGui::SameLine();
                            ImGui::TextColored(kYellow, "also used by %s", Settings::CommandName(static_cast<EditCommand>(j)));
                            break;
                        }
                    }
                }
                ImGui::PopID();
            }
        }
    }

    void Register()
    {
        if (!SKSEMenuFramework::IsInstalled()) {
            logger::info("SKSE Menu Framework not installed: no in-game settings page (the ini still works)");
            return;
        }
        FillShortcutText();
        SKSEMenuFramework::SetSection("Dynamic Book Framework");
        SKSEMenuFramework::AddSectionItem("Settings", RenderWriting);
        SKSEMenuFramework::AddSectionItem("Shortcuts", RenderShortcuts);
        SKSEMenuFramework::AddSectionItem("Create a book", RenderCreate);
        SKSEMenuFramework::AddSectionItem("Books from 1.x", RenderMigration);
        g_inputHook = SKSEMenuFramework::AddInputEvent(OnInput);
        logger::info("In-game settings added to SKSE Menu Framework");
    }
}
