#include "engine/ScaleformApi.h"

#include "core/Utf.h"
#include "engine/BookSession.h"
#include "engine/Books.h"
#include "engine/Flash.h"

namespace engine::ScaleformApi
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
                const auto flag = [&](std::uint32_t i, bool a_default) {
                    return a_params.argCount > i && a_params.args[i].IsBool() ? a_params.args[i].GetBool() : a_default;
                };
                const auto face = [&](std::uint32_t i) {
                    return a_params.argCount > i && a_params.args[i].IsString() ? Flash::ToU16(a_params.args[i]) : std::u16string();
                };
                const int copies = BookSession::Get().OnBookOpen(html, flag(1, false), flag(2, true), flag(3, true), face(4), face(5));
                a_params.retVal->SetNumber(copies);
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

        class OnPageOverflow : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params&) override { BookSession::Get().OnPageOverflow(); }
        };

        class OnEditBoundary : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override { BookSession::Get().OnEditBoundary(static_cast<int>(ArgNumber(a_params, 0))); }
        };

        // --- for book.swf replacements (Extended Book Menu); same as the C++ API ---------------
        class GetPage : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                const auto page = BookSession::Get().CurrentPage();
                a_params.retVal->SetNumber(page ? static_cast<double>(*page) : -1.0);
            }
        };

        class GetPageCount : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                const auto count = BookSession::Get().PageCount();
                a_params.retVal->SetNumber(count ? static_cast<double>(*count) : -1.0);
            }
        };

        class TurnToPage : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                const double page = ArgNumber(a_params, 0, -1);
                if (page >= 0) {
                    SKSE::GetTaskInterface()->AddUITask([page] { BookSession::Get().GoToPage(static_cast<std::size_t>(page)); });
                }
            }
        };

        class IsWriting : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override { a_params.retVal->SetBoolean(BookSession::Get().IsWriting()); }
        };

        class StartWriting : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params&) override { BookSession::Get().RequestStartWriting(); }
        };

        class StopWriting : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params&) override { BookSession::Get().RequestStopWriting(); }
        };

        // Bookmarks of the open book: [{page, label, color}], sorted by position in the book.
        class GetBookmarks : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                a_params.movie->CreateArray(a_params.retVal);
                const auto book = BookSession::Get().OpenBook();
                for (const auto& info : Books::ListBookmarks(book)) {
                    RE::GFxValue entry, label;
                    a_params.movie->CreateObject(&entry);
                    a_params.movie->CreateString(&label, core::ToUtf8(info.mark.label).c_str());
                    entry.SetMember("page", RE::GFxValue(info.page ? static_cast<double>(*info.page) : -1.0));
                    entry.SetMember("label", label);
                    entry.SetMember("color", RE::GFxValue(static_cast<double>(info.mark.color)));
                    a_params.retVal->PushBack(entry);
                }
            }
        };

        // AddBookmark(page = -1 left page, label = "", color = 0) : index, -1 = failed
        class AddBookmark : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                const double page = ArgNumber(a_params, 0, -1);
                const auto   label = a_params.argCount > 1 ? Flash::ToU16(a_params.args[1]) : std::u16string{};
                const auto   color = static_cast<std::uint32_t>(std::max(0.0, ArgNumber(a_params, 2, 0)));
                const auto   index = Books::AddBookmark(BookSession::Get().OpenBook(),
                      page >= 0 ? std::optional(static_cast<std::size_t>(page)) : std::nullopt, label, color);
                a_params.retVal->SetNumber(index ? static_cast<double>(*index) : -1.0);
            }
        };

        class RemoveBookmark : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                const double index = ArgNumber(a_params, 0, -1);
                a_params.retVal->SetBoolean(index >= 0 && Books::RemoveBookmark(BookSession::Get().OpenBook(), static_cast<std::size_t>(index)));
            }
        };

        class GoToBookmark : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                const double index = ArgNumber(a_params, 0, -1);
                a_params.retVal->SetBoolean(index >= 0 && Books::GoToBookmark(static_cast<std::size_t>(index)));
            }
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
            Add<OnPageOverflow>(a_view, a_root, "OnPageOverflow");
            Add<OnEditBoundary>(a_view, a_root, "OnEditBoundary");
            Add<GetPage>(a_view, a_root, "GetPage");
            Add<GetPageCount>(a_view, a_root, "GetPageCount");
            Add<TurnToPage>(a_view, a_root, "TurnToPage");
            Add<IsWriting>(a_view, a_root, "IsWriting");
            Add<StartWriting>(a_view, a_root, "StartWriting");
            Add<StopWriting>(a_view, a_root, "StopWriting");
            Add<GetBookmarks>(a_view, a_root, "GetBookmarks");
            Add<AddBookmark>(a_view, a_root, "AddBookmark");
            Add<RemoveBookmark>(a_view, a_root, "RemoveBookmark");
            Add<GoToBookmark>(a_view, a_root, "GoToBookmark");
            Add<Log>(a_view, a_root, "Log");
            return true;
        }
    }

    bool Register()
    {
        const auto* scaleform = SKSE::GetScaleformInterface();
        if (!scaleform || !scaleform->Register(Install, "DynamicBookFramework")) {
            logger::critical("Scaleform interface registration failed");
            return false;
        }
        logger::info("Scaleform API registered (_global.skse.plugins.DynamicBookFramework)");
        return true;
    }
}
