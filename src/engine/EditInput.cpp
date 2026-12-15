#include "engine/EditInput.h"

#include "Settings.h"
#include "core/Shortcut.h"
#include "engine/BookMouse.h"
#include "engine/BookSession.h"
#include "engine/BookNotes.h"
#include "engine/FillSession.h"
#include "engine/KeyboardLayout.h"

namespace engine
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

        bool IsDown(std::uint32_t a_scanCode)
        {
            auto* input = RE::BSInputDeviceManager::GetSingleton();
            auto* keyboard = input ? input->GetKeyboard() : nullptr;
            return keyboard && keyboard->IsPressed(a_scanCode);
        }

        bool ShiftDown() { return IsDown(0x2A) || IsDown(0x36); }
        bool CtrlDown() { return IsDown(0x1D) || IsDown(0x9D); }
        bool AltDown() { return IsDown(0x38) || IsDown(0xB8); }

        void QueueKey(RE::GFxKey::Code a_key)
        {
            const bool shift = ShiftDown();
            SKSE::GetTaskInterface()->AddUITask([a_key, shift] { BookSession::Get().EditKey(a_key, shift); });
        }

        // Ctrl shortcuts (configurable). Two sources, because neither always arrives:
        //   - the character Windows makes for Ctrl+letter (while writing, letter keys come only as
        //     characters). Skyrim drops some of them: Ctrl+M is a carriage return and never arrives.
        //   - the key press, read as the letter the key has on the player's layout (AZERTY...). While
        //     writing, the game may not send it for letter keys.
        // Whichever comes first runs the command; the other one is ignored (same command within 150 ms).
        std::optional<EditCommand> ShortcutFor(char32_t a_key)
        {
            if (a_key == 0) {
                return std::nullopt;
            }
            return Settings::Get().CommandFor({ ShiftDown(), AltDown(), a_key });
        }

        std::optional<EditCommand>            g_lastCommand;
        std::chrono::steady_clock::time_point g_lastCommandTime;

        // Returns true if a_key (a letter / digit) is a shortcut; queues it unless it just ran.
        bool QueueShortcut(char32_t a_key, bool a_reading, const char* a_source)
        {
            const auto command = ShortcutFor(a_key);
            if (Settings::Get().debug) {
                logger::info("Ctrl+{} ({}) shift={} alt={} -> {}{}", a_key ? static_cast<char>(a_key) : '?', a_source, ShiftDown(), AltDown(),
                    command ? Settings::CommandName(*command) : "no shortcut",
                    command && a_reading && !Settings::WorksWhileReading(*command) ? " (not while reading)" : "");
            }
            if (!command || (a_reading && !Settings::WorksWhileReading(*command))) {
                return false;
            }
            const auto now = std::chrono::steady_clock::now();
            if (g_lastCommand == command && now - g_lastCommandTime < 150ms) {
                return true;  // the same press, from the other source
            }
            g_lastCommand = command;
            g_lastCommandTime = now;
            const auto c = *command;
            SKSE::GetTaskInterface()->AddUITask([c] { BookSession::Get().Command(c); });
            return true;
        }

        // --- fill-in puzzles: keys go to the blanks (Esc is left to the menu: it closes the book) ---
        enum class FillOp
        {
            kNone,
            kBackspace,
            kDelete,
            kPrev,
            kNext,
            kHome,
            kEnd,
            kEnter
        };

        FillOp FillOpFor(std::uint32_t a_scanCode)
        {
            switch (a_scanCode) {
            case 0x0E: return FillOp::kBackspace;
            case 0xD3: return FillOp::kDelete;
            case 0xCB:
            case 0xC8: return FillOp::kPrev;  // left / up
            case 0xCD:
            case 0xD0: return FillOp::kNext;  // right / down
            case 0xC7: return FillOp::kHome;
            case 0xCF: return FillOp::kEnd;
            case kEnter:
            case kNumpadEnter: return FillOp::kEnter;
            default: return FillOp::kNone;
            }
        }

        void QueueFillOp(FillOp a_op)
        {
            SKSE::GetTaskInterface()->AddUITask([a_op] {
                switch (a_op) {
                case FillOp::kBackspace: FillSession::Backspace(); break;
                case FillOp::kDelete: FillSession::Delete(); break;
                case FillOp::kPrev: FillSession::Move(-1); break;
                case FillOp::kNext: FillSession::Move(+1); break;
                case FillOp::kHome: FillSession::Home(); break;
                case FillOp::kEnd: FillSession::End(); break;
                case FillOp::kEnter: FillSession::Enter(); break;
                default: break;
                }
            });
        }

        // On a puzzle page keys go to its blanks, but to a note laid on the book while it is written on;
        // Enter with a note up (not a codex: read while solving) starts that.
        bool NoteTakesKey(RE::InputEvent* a_event)
        {
            if (BookNotes::IsWriting()) {
                return true;
            }
            const auto* button = a_event->AsButtonEvent();
            return button && a_event->GetDevice() == RE::INPUT_DEVICE::kKeyboard && button->IsDown() &&
                   button->GetIDCode() == Settings::Get().editKey && BookNotes::IsNoteUpForInput();
        }

        void QueueChar(std::uint32_t a_char)
        {
            SKSE::GetTaskInterface()->AddUITask([a_char] { BookSession::Get().TypeChar(a_char); });
        }

        void QueueNewline()
        {
            SKSE::GetTaskInterface()->AddUITask([] { BookSession::Get().NewParagraph(); });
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
            if (BookMouse::Handle(event)) {
                continue;
            }
            if (FillSession::IsActive() && !NoteTakesKey(event)) {
                if (const auto* ch = event->AsCharEvent()) {
                    if (!CtrlDown()) {
                        const std::uint32_t c = ch->keyCode;
                        SKSE::GetTaskInterface()->AddUITask([c] { FillSession::Type(c); });
                    }
                    continue;
                }
                const auto* button = event->AsButtonEvent();
                if (!button || event->GetDevice() != RE::INPUT_DEVICE::kKeyboard) {
                    continue;
                }
                const auto code = button->GetIDCode();
                if (code == kEscape && button->IsDown()) {
                    // typing mode may keep Esc from reaching the menu as Cancel: close the book ourselves
                    SKSE::GetTaskInterface()->AddUITask([] {
                        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                            queue->AddMessage(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                        }
                    });
                    continue;
                }
                const auto op = FillOpFor(code);
                if (op == FillOp::kNone) {
                    continue;
                }
                if (button->IsDown()) {
                    QueueFillOp(op);
                    _repeat = op == FillOp::kEnter ? Repeat{} : Repeat{ code, kRepeatDelay };
                } else if (button->IsHeld() && _repeat.scanCode == code && button->HeldDuration() >= _repeat.next) {
                    QueueFillOp(op);
                    _repeat.next += kRepeatRate * 4;  // moving between blanks: slower than characters
                } else if (button->IsUp() && _repeat.scanCode == code) {
                    _repeat = {};
                }
                continue;
            }
            if (const auto* ch = event->AsCharEvent()) {
                const std::uint32_t c = ch->keyCode;
                if (CtrlDown()) {
                    // a shortcut; or AltGr (Ctrl+Alt) typing @, EUR... on many layouts. Ctrl+letter never types.
                    const bool shortcut = QueueShortcut(core::ShortcutKey(c), !session.IsWriting(), "character");
                    if (shortcut || !AltDown() || !session.IsWriting()) {
                        continue;
                    }
                }
                if (!session.IsWriting()) {
                    continue;
                }
                if (c >= 0x20 && c != 0x7F) {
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

            if (button->IsDown() && CtrlDown() && QueueShortcut(KeyboardLayout::ShortcutChar(code), !session.IsWriting(), "key")) {
                continue;
            }

            if (!session.IsWriting()) {
                if (code == Settings::Get().editKey && button->IsDown()) {
                    session.RequestStartWriting();
                }
                continue;
            }

            if (code == kEscape) {
                if (button->IsDown()) {
                    session.RequestStopWriting();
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
