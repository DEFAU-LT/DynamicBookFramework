#include "engine/BookMenuHook.h"

#include "Settings.h"
#include "engine/BookSession.h"

namespace engine::BookMenuHook
{
    namespace
    {
        using Result = RE::UI_MESSAGE_RESULTS;
        using Type = RE::UI_MESSAGE_TYPE;

        const char* UserEventName(const RE::UIMessage& a_msg)
        {
            const auto* data = static_cast<const RE::BSUIMessageData*>(a_msg.data);
            return data && data->fixedStr.c_str() ? data->fixedStr.c_str() : "";
        }

        struct ProcessMessage
        {
            static Result Thunk(RE::BookMenu* a_this, RE::UIMessage& a_msg)
            {
                auto&      session = BookSession::Get();
                const auto type = *a_msg.type;

                switch (type) {
                case Type::kHide:
                case Type::kForceHide:
                    session.OnMenuClose();
                    break;

                case Type::kUserEvent:
                    // our own page turns (caret moved to a page that is not on screen) go through
                    if (a_msg.data && session.ConsumeOwnTurnEvent(static_cast<const RE::BSUIMessageData*>(a_msg.data)->fixedStr)) {
                        break;
                    }
                    if (session.IsCapturingInput()) {
                        if (Settings::Get().debug) {
                            logger::info("swallowed user event '{}'", UserEventName(a_msg));
                        }
                        // Esc/Tab map to Cancel in menus: leave edit mode instead of closing.
                        if (const auto* events = RE::UserEvents::GetSingleton();
                            events && session.IsWriting() && a_msg.data &&
                            static_cast<const RE::BSUIMessageData*>(a_msg.data)->fixedStr == events->cancel) {
                            session.StopWriting();
                        }
                        return Result::kHandled;
                    }
                    break;

                case Type::kScaleformEvent:
                    // Keyboard reaches the edit field through our input sink, never through the menu.
                    if (session.IsCapturingInput()) {
                        return Result::kHandled;
                    }
                    break;

                default:
                    break;
                }
                return _original(a_this, a_msg);
            }

            static inline REL::Relocation<decltype(Thunk)> _original;
        };

        // Called every frame while the book is open: lets the session retry things that must wait
        // for the page-turn animation (turning several spreads in a row).
        struct AdvanceMovie
        {
            static void Thunk(RE::BookMenu* a_this, float a_interval, std::uint32_t a_currentTime)
            {
                _original(a_this, a_interval, a_currentTime);
                BookSession::Get().Tick();
            }

            static inline REL::Relocation<decltype(Thunk)> _original;
        };
    }

    void Install()
    {
        REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_BookMenu[0] };
        ProcessMessage::_original = vtbl.write_vfunc(0x4, ProcessMessage::Thunk);
        AdvanceMovie::_original = vtbl.write_vfunc(0x5, AdvanceMovie::Thunk);
        logger::info("Hooked BookMenu::ProcessMessage and AdvanceMovie");
    }
}
