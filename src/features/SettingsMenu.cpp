#include "features/SettingsMenu.h"

#include "Settings.h"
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
        g_inputHook = SKSEMenuFramework::AddInputEvent(OnInput);
        logger::info("In-game settings added to SKSE Menu Framework");
    }
}
