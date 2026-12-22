#include "engine/Addons.h"
#include "engine/BookMouse.h"

#include "Settings.h"
#include "engine/BookScene.h"
#include "engine/BookSession.h"

namespace engine::BookMouse
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        constexpr std::uint32_t kLeftButton = 0;
        constexpr std::uint32_t kRightButton = 1;
        constexpr auto          kDoubleClick = 400ms;
        constexpr float         kDoubleClickSlop = 0.01f;  // of the screen

        std::atomic<std::int64_t> g_lastPress{ 0 };  // Clock ticks
        std::atomic<std::int64_t> g_lastNotesPress{ 0 };
        std::atomic<std::int64_t> g_lastWheel{ 0 };  // a press that was for the notes (Shift, or sending one away)
        std::atomic<bool>         g_dragQueued{ false };
        std::atomic<bool>         g_cursorShown{ false };
        bool                      g_held{ false };  // input thread only
        Clock::time_point         g_lastLeft{};
        std::pair<float, float>   g_lastLeftAt{ -1.0f, -1.0f };

        bool ShiftDown()
        {
            auto* input = RE::BSInputDeviceManager::GetSingleton();
            auto* keyboard = input ? input->GetKeyboard() : nullptr;
            return keyboard && (keyboard->IsPressed(0x2A) || keyboard->IsPressed(0x36));
        }

        bool Active()
        {
            return Settings::Get().mouse && g_cursorShown.load();
        }

        void QueuePress(bool a_doubleClick)
        {
            SKSE::GetTaskInterface()->AddUITask([a_doubleClick] {
                const auto cursor = BookScene::Cursor();
                const auto hit = cursor ? BookScene::Pick(cursor->first, cursor->second) : std::nullopt;
                if (hit) {
                    BookSession::Get().MouseDown(*hit, a_doubleClick);
                } else if (Settings::Get().debug && cursor) {
                    logger::info("mouse: press at ({:.3f}, {:.3f}) is not on a page", cursor->first, cursor->second);
                }
            });
        }

        void QueueDrag()
        {
            if (g_dragQueued.exchange(true)) {
                return;  // one at a time: the cursor is read when the task runs
            }
            SKSE::GetTaskInterface()->AddUITask([] {
                g_dragQueued = false;
                const auto cursor = BookScene::Cursor();
                if (const auto hit = cursor ? BookScene::Pick(cursor->first, cursor->second) : std::nullopt) {
                    BookSession::Get().MouseDrag(*hit);
                }
            });
        }
    }

    bool Handle(const RE::InputEvent* a_event)
    {
        if (!a_event || !Active() || a_event->GetDevice() != RE::INPUT_DEVICE::kMouse) {
            return false;
        }
        if (a_event->GetEventType() == RE::INPUT_EVENT_TYPE::kMouseMove) {
            if (g_held) {
                QueueDrag();
            }
            return true;
        }
        const auto* button = a_event->AsButtonEvent();
        if (!button) {
            return false;
        }
        const auto code = button->GetIDCode();
        if (code != kLeftButton && code != kRightButton) {
            g_lastWheel = Clock::now().time_since_epoch().count();
            return false;  // the wheel
        }
        if (button->IsDown() && Addons::OverOverlay()) {
            // on an add-on's interface (API v9): its movie has the click; no writing, no page turn
            g_lastNotesPress = Clock::now().time_since_epoch().count();
            if (Settings::Get().debug) {
                logger::info("mouse: press on an add-on's interface");
            }
            return true;
        }
        if (button->IsDown()) {
            g_lastPress = Clock::now().time_since_epoch().count();
            if (Addons::OnMouse(code == kRightButton, ShiftDown())) {
                g_lastNotesPress = Clock::now().time_since_epoch().count();  // Shift+click (notes), or a click sending one away
                return true;
            }
            if (code == kLeftButton) {
                const auto now = Clock::now();
                const auto at = BookScene::Cursor().value_or(std::pair{ -1.0f, -1.0f });
                const bool doubleClick = now - g_lastLeft < kDoubleClick && std::abs(at.first - g_lastLeftAt.first) < kDoubleClickSlop &&
                                         std::abs(at.second - g_lastLeftAt.second) < kDoubleClickSlop;
                g_lastLeft = doubleClick ? Clock::time_point{} : now;  // a third press starts over
                g_lastLeftAt = at;
                g_held = true;
                QueuePress(doubleClick);
            }
        } else if (button->IsUp() && code == kLeftButton) {
            g_held = false;
            SKSE::GetTaskInterface()->AddUITask([] { BookSession::Get().MouseUp(); });
        } else if (button->IsHeld() && code == kLeftButton) {
            QueueDrag();
        }
        return true;
    }

    bool FromNotesPress()
    {
        const auto last = Clock::time_point(Clock::duration(g_lastNotesPress.load()));
        return Clock::now() - last < 500ms;
    }

    bool FromWheel()
    {
        const auto last = Clock::time_point(Clock::duration(g_lastWheel.load()));
        return Clock::now() - last < 200ms;
    }

    bool FromOurPress()
    {
        if (!Active()) {
            return false;
        }
        const auto last = Clock::time_point(Clock::duration(g_lastPress.load()));
        return Clock::now() - last < 500ms;
    }

    void OnMenuShow(RE::IMenu* a_menu)
    {
        if (!a_menu || !Settings::Get().mouse) {
            return;
        }
        // the vanilla Book Menu has no cursor: give it one
        a_menu->menuFlags.set(RE::UI_MENU_FLAGS::kUsesCursor);
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            queue->AddMessage(RE::CursorMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
        }
        g_cursorShown = true;
        g_held = false;
    }

    void OnMenuHide(RE::IMenu* a_menu)
    {
        if (!g_cursorShown.exchange(false)) {
            return;
        }
        if (a_menu) {
            a_menu->menuFlags.reset(RE::UI_MENU_FLAGS::kUsesCursor);
        }
        // hide the cursor again unless another open menu uses it
        if (auto* ui = RE::UI::GetSingleton()) {
            for (auto& menu : ui->menuStack) {
                if (menu && menu.get() != a_menu && menu->UsesCursor()) {
                    return;
                }
            }
        }
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            queue->AddMessage(RE::CursorMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
        }
    }
}
