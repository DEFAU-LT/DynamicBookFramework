#include "game/EditInput.h"

#include "Settings.h"
#include "game/BookSession.h"
#include "game/Flash.h"

namespace game
{
    namespace
    {
        constexpr std::uint32_t kEscape = 0x01;
        constexpr std::uint32_t kEnter = 0x1C;
        constexpr std::uint32_t kNumpadEnter = 0x9C;

        constexpr float kRepeatDelay = 0.45f;
        constexpr float kRepeatRate = 0.035f;

        // DirectInput scan code -> GFx key for the keys an edit field needs as key events.
        // Printable characters arrive separately as CharEvents.
        std::optional<RE::GFxKey::Code> NavigationKey(std::uint32_t a_scanCode)
        {
            switch (a_scanCode) {
            case 0x0E: return RE::GFxKey::kBackspace;
            case 0xD3: return RE::GFxKey::kDelete;
            case 0xCB: return RE::GFxKey::kLeft;
            case 0xCD: return RE::GFxKey::kRight;
            case 0xC8: return RE::GFxKey::kUp;
            case 0xD0: return RE::GFxKey::kDown;
            case 0xC7: return RE::GFxKey::kHome;
            case 0xCF: return RE::GFxKey::kEnd;
            default: return std::nullopt;
            }
        }

        void QueueKey(RE::GFxKey::Code a_key)
        {
            SKSE::GetTaskInterface()->AddUITask([a_key] { Flash::EditKey(Flash::BookMovie(), a_key); });
        }

        void QueueChar(std::uint32_t a_char)
        {
            SKSE::GetTaskInterface()->AddUITask([a_char] { Flash::SendChar(Flash::BookMovie(), a_char); });
        }

        void QueueNewline()
        {
            SKSE::GetTaskInterface()->AddUITask([] { Flash::InsertText(Flash::BookMovie(), u"\n"); });
        }
    }

    void EditInput::Register()
    {
        if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
            input->AddEventSink<RE::InputEvent*>(GetSingleton());
            logger::info("Edit input registered (edit key 0x{:X})", Settings::Get().editKey);
        }
    }

    RE::BSEventNotifyControl EditInput::ProcessEvent(RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>*)
    {
        auto& session = BookSession::Get();
        if (!a_event || !session.IsOpen()) {
            return RE::BSEventNotifyControl::kContinue;
        }
        if (auto* ui = RE::UI::GetSingleton(); !ui || ui->IsMenuOpen(RE::Console::MENU_NAME)) {
            return RE::BSEventNotifyControl::kContinue;
        }

        const bool debug = Settings::Get().debug;
        for (auto* event = *a_event; event; event = event->next) {
            if (const auto* ch = event->AsCharEvent()) {
                const std::uint32_t c = ch->keyCode;
                if (session.IsEditing() && c >= 0x20 && c != 0x7F) {
                    if (debug) {
                        logger::info("char U+{:04X}", c);
                    }
                    QueueChar(c);
                }
                continue;
            }

            const auto* button = event->AsButtonEvent();
            if (!button || event->GetDevice() != RE::INPUT_DEVICE::kKeyboard) {
                continue;
            }
            const std::uint32_t code = button->GetIDCode();

            if (!session.IsEditing()) {
                if (code == Settings::Get().editKey && button->IsDown()) {
                    session.RequestBeginEdit();
                }
                continue;
            }

            if (code == kEscape) {
                if (button->IsDown()) {
                    session.RequestEndEdit();
                }
                continue;
            }

            if (code == kEnter || code == kNumpadEnter) {
                if (button->IsDown()) {
                    QueueNewline();
                }
                continue;
            }

            const auto key = NavigationKey(code);
            if (!key) {
                continue;
            }
            if (button->IsDown()) {
                if (debug) {
                    logger::info("key down {}", static_cast<int>(*key));
                }
                QueueKey(*key);
                _repeat = { code, kRepeatDelay };
            } else if (button->IsHeld() && _repeat.scanCode == code && button->HeldDuration() >= _repeat.next) {
                QueueKey(*key);
                _repeat.next += kRepeatRate;
            } else if (button->IsUp()) {
                if (_repeat.scanCode == code) {
                    _repeat = {};
                }
            }
        }
        return RE::BSEventNotifyControl::kContinue;
    }
}
