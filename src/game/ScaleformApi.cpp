#include "game/ScaleformApi.h"

#include "core/Utf.h"
#include "game/BookSession.h"
#include "game/Flash.h"

namespace game::ScaleformApi
{
    namespace
    {
        void ReturnString(RE::GFxFunctionHandler::Params& a_params, std::u16string_view a_text)
        {
            // Managed string: AS keeps its own copy.
            const std::string utf8 = core::ToUtf8(a_text);
            a_params.movie->CreateString(a_params.retVal, utf8.c_str());
        }

        double ArgNumber(const RE::GFxFunctionHandler::Params& a_params, std::uint32_t a_index, double a_default = 0)
        {
            return a_index < a_params.argCount && a_params.args[a_index].IsNumber() ? a_params.args[a_index].GetNumber() : a_default;
        }

        class OnBookOpen : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                if (a_params.argCount < 1) {
                    return;
                }
                const auto html = Flash::ToU16(a_params.args[0]);
                const bool isNote = a_params.argCount > 1 && a_params.args[1].IsBool() && a_params.args[1].GetBool();
                BookSession::Get().OnBookOpen(html, isNote);
            }
        };

        class GetSlotText : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                const auto slot = static_cast<std::size_t>(std::max(0.0, ArgNumber(a_params, 0)));
                ReturnString(a_params, BookSession::Get().GetSlotText(slot));
            }
        };

        class TurnPage : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                const bool ok = BookSession::Get().TurnPage(static_cast<int>(ArgNumber(a_params, 0)));
                a_params.retVal->SetBoolean(ok);
            }
        };

        class PrepForClose : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params&) override { BookSession::Get().PrepForClose(); }
        };

        class Log : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                if (a_params.argCount > 0) {
                    logger::info("[book.swf] {}", core::ToUtf8(Flash::ToU16(a_params.args[0])));
                }
            }
        };

        template <class Handler>
        void Add(RE::GFxMovieView* a_view, RE::GFxValue* a_object, const char* a_name)
        {
            // One handler instance per type, shared by every movie (CreateFunction adds a reference).
            static auto* handler = new Handler();
            RE::GFxValue fn;
            a_view->CreateFunction(&fn, handler);
            a_object->SetMember(a_name, fn);
        }

        bool Install(RE::GFxMovieView* a_view, RE::GFxValue* a_root)
        {
            if (!a_view || !a_root) {
                return false;
            }
            Add<OnBookOpen>(a_view, a_root, "OnBookOpen");
            Add<GetSlotText>(a_view, a_root, "GetSlotText");
            Add<TurnPage>(a_view, a_root, "TurnPage");
            Add<PrepForClose>(a_view, a_root, "PrepForClose");
            Add<Log>(a_view, a_root, "Log");
            return true;
        }
    }

    bool Register()
    {
        const auto* scaleform = SKSE::GetScaleformInterface();
        if (!scaleform || !scaleform->Register(Install, "NewMod")) {
            logger::critical("Scaleform interface registration failed");
            return false;
        }
        logger::info("Scaleform API registered (_global.skse.plugins.NewMod)");
        return true;
    }
}
