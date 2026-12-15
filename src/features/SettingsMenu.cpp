#include "features/SettingsMenu.h"

#include "Settings.h"
#include "engine/Books.h"
#include "engine/CreatedBooks.h"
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
            Tooltip("Press it in an open book to write. Esc stops.");

            if (ImGui::Checkbox("Use the mouse", &settings.mouse)) {
                Changed();
            }
            Tooltip("Click to place the cursor, drag to select, double-click a word.");

            if (ImGui::Checkbox("Needs an inkwell and a quill", &settings.inkAndQuill)) {
                Changed();
            }
            Tooltip("You can only write while carrying an Inkwell and a Quill. They are not used up.");

            if (ImGui::Checkbox("Hardcore: permanent ink", &settings.hardcore)) {
                Hardcore::Apply();
                Changed();
            }
            Tooltip("No Backspace, Delete, Cut or Undo, and you can only write at the end of the book.\n"
                    "Bold, italic and crossing out still work.");

            static const char* const kLoreBooks[] = { "Editable", "Add only", "Read-only" };
            ImGui::SetNextItemWidth(200.0f);
            if (ImGui::Combo("Books that already have text", &settings.loreBooks, kLoreBooks, 3)) {
                Changed();
            }
            Tooltip("Books, notes and letters you find.\n"
                    "Add only: you can write after the original text, not change it.\n"
                    "Your own books are always editable.");

            ImGui::SeparatorText("Fonts");
            static const char* const kFonts[] = { "Automatic", "Never", "Always" };
            int fontChoice = settings.fontCopies + 1;
            ImGui::SetNextItemWidth(200.0f);
            if (ImGui::Combo("Bold and italic", &fontChoice, kFonts, 3)) {
                settings.fontCopies = fontChoice - 1;
                Changed();
            }
            Tooltip("Automatic is right for most setups: bold and italic turn off by themselves\n"
                    "with a font mod this mod has no patch for.");

            ImGui::SeparatorText("Animations");
            if (ImGui::Checkbox("Read and write in the world", &settings.animations)) {
                Changed();
            }
            Tooltip("Your character holds the book and writes in it.\n"
                    "Needs Open Animation Replacer, and an unpaused-menus mod (like Skyrim Souls RE) to be seen.");

            ImGui::SeparatorText("Troubleshooting");
            if (ImGui::Checkbox("Extra logging", &settings.debug)) {
                Changed();
            }
            Tooltip("More detail in DynamicBookFramework.log, for bug reports.");

            ImGui::Spacing();
            if (ImGui::Button("Reset to defaults")) {
                settings.ResetToDefaults();
                Hardcore::Apply();
                FillShortcutText();
                Changed();
            }
            ImGui::TextDisabled("Changes apply at once.");
        }

        // --- Create a book: a new book that looks like any book you carry ----------------------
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
                        g_lookChoices.push_back({ item->GetFormID(), name && *name ? name : "?" });
                    }
                }
            }
            std::ranges::sort(g_lookChoices, {}, &BookChoice::name);
            g_lookIndex = 0;
        }

        // --- Rename: books you crafted or created ----------------------------------------------
        std::vector<BookChoice> g_ownBooks;
        int                     g_ownIndex = 0;
        std::array<char, 128>   g_renameTo{};
        std::string             g_renameStatus;

        void RefreshOwnBooks()
        {
            g_ownBooks.clear();
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                for (const auto& [item, data] : player->GetInventory([](RE::TESBoundObject& a_item) {
                         return a_item.GetFormType() == RE::FormType::Book && engine::CreatedBooks::IsCreated(a_item.GetFormID());
                     })) {
                    if (item && data.first > 0) {
                        const char* name = item->GetName();
                        g_ownBooks.push_back({ item->GetFormID(), name && *name ? name : "?" });
                    }
                }
            }
            std::ranges::sort(g_ownBooks, {}, &BookChoice::name);
            g_ownIndex = 0;
            g_renameTo = {};
            if (!g_ownBooks.empty()) {
                std::snprintf(g_renameTo.data(), g_renameTo.size(), "%s", g_ownBooks[0].name.c_str());
            }
        }

        void RenderRename()
        {
            ImGui::SeparatorText("Rename a book");
            if (g_ownBooks.empty()) {
                RefreshOwnBooks();
            }
            if (g_ownBooks.empty()) {
                ImGui::TextDisabled("Carry a book you crafted or created here to rename it.");
            } else {
                g_ownIndex = std::clamp(g_ownIndex, 0, static_cast<int>(g_ownBooks.size()) - 1);
                ImGui::SetNextItemWidth(320.0f);
                if (ImGui::BeginCombo("Book", g_ownBooks[g_ownIndex].name.c_str())) {
                    for (int i = 0; i < static_cast<int>(g_ownBooks.size()); ++i) {
                        ImGui::PushID(i);
                        if (ImGui::Selectable(g_ownBooks[i].name.c_str(), i == g_ownIndex)) {
                            g_ownIndex = i;
                            std::snprintf(g_renameTo.data(), g_renameTo.size(), "%s", g_ownBooks[i].name.c_str());
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Refresh##own")) {
                RefreshOwnBooks();
            }
            if (g_ownBooks.empty()) {
                return;
            }
            ImGui::SetNextItemWidth(320.0f);
            ImGui::InputText("New name", g_renameTo.data(), g_renameTo.size());
            ImGui::BeginDisabled(g_renameTo[0] == '\0');
            if (ImGui::Button("Rename")) {
                const RE::FormID  id = g_ownBooks[g_ownIndex].id;
                const std::string name = g_renameTo.data();
                g_ownBooks[g_ownIndex].name = name;
                g_renameStatus.clear();
                SKSE::GetTaskInterface()->AddTask([id, name] {
                    g_renameStatus = engine::CreatedBooks::SetTitle(id, name) ? std::format("Renamed to '{}'.", name) : "The book could not be renamed.";
                });
            }
            ImGui::EndDisabled();
            if (!g_renameStatus.empty()) {
                ImGui::TextDisabled("%s", g_renameStatus.c_str());
            }
        }

        void __stdcall RenderCreate()
        {
            ImGui::SeparatorText("Create a book");
            ImGui::TextWrapped("A new, empty book that looks like one you carry. Blank journals and notes can also be crafted at a tanning rack.");
            ImGui::Spacing();
            ImGui::SetNextItemWidth(320.0f);
            ImGui::InputText("Title", g_newTitle.data(), g_newTitle.size());

            if (g_lookChoices.empty()) {
                RefreshLookChoices();
            }
            if (g_lookChoices.empty()) {
                ImGui::TextColored(kYellow, "Carry at least one book to copy its look.");
            } else {
                g_lookIndex = std::clamp(g_lookIndex, 0, static_cast<int>(g_lookChoices.size()) - 1);
                ImGui::SetNextItemWidth(320.0f);
                if (ImGui::BeginCombo("Looks like", g_lookChoices[g_lookIndex].name.c_str())) {
                    for (int i = 0; i < static_cast<int>(g_lookChoices.size()); ++i) {
                        ImGui::PushID(i);
                        if (ImGui::Selectable(g_lookChoices[i].name.c_str(), i == g_lookIndex)) {
                            g_lookIndex = i;
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Refresh")) {
                RefreshLookChoices();
            }

            ImGui::BeginDisabled(g_lookChoices.empty() || g_newTitle[0] == '\0');
            if (ImGui::Button("Create")) {
                const RE::FormID  look = g_lookChoices[g_lookIndex].id;
                const std::string title = g_newTitle.data();
                g_createStatus.clear();
                SKSE::GetTaskInterface()->AddTask([look, title] {
                    const auto id = engine::Books::CreateBook(look, title);
                    auto*      book = id ? RE::TESForm::LookupByID<RE::TESObjectBOOK>(id) : nullptr;
                    auto*      player = RE::PlayerCharacter::GetSingleton();
                    if (book && player) {
                        player->AddObjectToContainer(book, nullptr, 1, nullptr);
                        RE::SendHUDMessage::ShowInventoryChangeMessage(book, 1, true, true);  // as picking it up
                        RE::SendUIMessage::SendInventoryUpdateMessage(player, book);
                        g_createStatus = std::format("'{}' is in your inventory.", title);
                    } else {
                        g_createStatus = "The book could not be created (see DynamicBookFramework.log).";
                    }
                });
            }
            ImGui::EndDisabled();
            if (!g_createStatus.empty()) {
                ImGui::TextDisabled("%s", g_createStatus.c_str());
            }

            ImGui::Spacing();
            RenderRename();
        }

        void __stdcall RenderShortcuts()
        {
            auto& settings = Settings::Get();
            ImGui::TextWrapped("Ctrl + a letter or number, with Shift or Alt if you like (Ctrl+Shift+B). Uses the letter your keyboard types.");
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
                    ImGui::TextColored(kRed, "not valid (keeping %s)", core::ToString(settings.shortcuts[i]).c_str());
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
        SKSEMenuFramework::AddSectionItem("My books", RenderCreate);
        g_inputHook = SKSEMenuFramework::AddInputEvent(OnInput);
        logger::info("In-game settings added to SKSE Menu Framework");
    }
}
