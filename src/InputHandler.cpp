#include "InputHandler.h"

#include "Settings.h"

namespace
{
    // Runs on the game thread (queued through the task interface).
    void OnHotkeyDown()
    {
        logger::info("Hotkey pressed");
        RE::SendHUDMessage::ShowHUDMessage("Hotkey pressed");
    }

    void OnHotkeyUp() {}
}

void InputHandler::Register()
{
    if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
        input->AddEventSink<RE::InputEvent*>(GetSingleton());
        logger::info("InputHandler registered");
    }
}

RE::BSEventNotifyControl InputHandler::ProcessEvent(RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>*)
{
    if (!a_event) {
        return RE::BSEventNotifyControl::kContinue;
    }
    // Ignore the hotkey while typing in the console, in menus, or with the game paused.
    if (auto* ui = RE::UI::GetSingleton();
        ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::Console::MENU_NAME) || !ui->IsMenuOpen(RE::HUDMenu::MENU_NAME) ||
                  ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME))) {
        return RE::BSEventNotifyControl::kContinue;
    }

    for (auto* event = *a_event; event; event = event->next) {
        const auto* button = event->AsButtonEvent();
        if (!button || event->GetDevice() != RE::INPUT_DEVICE::kKeyboard || button->GetIDCode() != Settings::Get().hotkey) {
            continue;
        }
        // Queue so game state is never touched mid-input-dispatch.
        if (button->IsDown()) {
            SKSE::GetTaskInterface()->AddTask([] { OnHotkeyDown(); });
        } else if (button->IsUp()) {
            SKSE::GetTaskInterface()->AddTask([] { OnHotkeyUp(); });
        }
    }
    return RE::BSEventNotifyControl::kContinue;
}
