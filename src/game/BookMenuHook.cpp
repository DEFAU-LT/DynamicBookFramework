#include "game/BookMenuHook.h"

#include "Settings.h"
#include "game/BookSession.h"

namespace game::BookMenuHook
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
                    if (session.IsCapturingInput()) {
                        if (Settings::Get().debug) {
                            logger::info("swallowed user event '{}'", UserEventName(a_msg));
                        }
                        // Esc/Tab map to Cancel in menus: leave edit mode instead of closing.
                        if (const auto* events = RE::UserEvents::GetSingleton();
                            events && session.IsEditing() && a_msg.data &&
                            static_cast<const RE::BSUIMessageData*>(a_msg.data)->fixedStr == events->cancel) {
                            session.EndEdit();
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
    }

    void Install()
    {
        REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_BookMenu[0] };
        ProcessMessage::_original = vtbl.write_vfunc(0x4, ProcessMessage::Thunk);
        logger::info("Hooked BookMenu::ProcessMessage");
    }
}
