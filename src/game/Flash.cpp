#include "game/Flash.h"

#include "core/Utf.h"

namespace game::Flash
{
    namespace
    {
        constexpr auto kInstance = "BookMenu.BookMenuInstance.";

        bool Call(RE::GFxMovieView* a_movie, const char* a_method, RE::GFxValue* a_result, const RE::GFxValue* a_args, std::uint32_t a_count)
        {
            if (!a_movie) {
                return false;
            }
            const auto path = std::string(kInstance) + a_method;
            const bool ok = a_movie->Invoke(path.c_str(), a_result, a_args, a_count);
            if (!ok) {
                logger::warn("Flash: Invoke {} failed (is our book.swf installed?)", path);
            }
            return ok;
        }
    }

    RE::GFxMovieView* BookMovie()
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) {
            return nullptr;
        }
        const auto menu = ui->GetMenu<RE::BookMenu>();
        return menu ? menu->GetRuntimeData().book.get() : nullptr;
    }

    std::u16string ToU16(const RE::GFxValue& a_value)
    {
        if (a_value.IsString()) {
            const char* s = a_value.GetString();
            return s ? core::ToUtf16(s) : std::u16string{};
        }
        if (a_value.IsStringW()) {
            const wchar_t* s = a_value.GetStringW();
            static_assert(sizeof(wchar_t) == sizeof(char16_t));
            return s ? std::u16string(reinterpret_cast<const char16_t*>(s)) : std::u16string{};
        }
        return {};
    }

    core::Measurer MakeMeasurer(RE::GFxMovieView* a_movie)
    {
        return [a_movie](std::u16string_view a_text) -> std::size_t {
            const std::string utf8 = core::ToUtf8(a_text);
            RE::GFxValue      arg;
            arg.SetString(utf8.c_str());  // unmanaged is fine: Invoke is synchronous
            RE::GFxValue result;
            if (!Call(a_movie, "MeasurePage", &result, &arg, 1) || !result.IsNumber()) {
                return a_text.size();  // no layout available: one page per chunk
            }
            const double chars = result.GetNumber();
            if (chars <= 0) {
                return 0;
            }
            // Flash counts characters, the model counts UTF-16 units.
            return core::CodePointsToUnits(a_text, static_cast<std::size_t>(chars));
        };
    }

    void RefreshSlots(RE::GFxMovieView* a_movie)
    {
        RE::GFxValue result;
        Call(a_movie, "RefreshSlots", &result, nullptr, 0);
    }

    bool BeginEdit(RE::GFxMovieView* a_movie, std::size_t a_slot, std::size_t a_caretChars)
    {
        RE::GFxValue args[2];
        args[0].SetNumber(static_cast<double>(a_slot));
        args[1].SetNumber(static_cast<double>(a_caretChars));
        RE::GFxValue result;
        return Call(a_movie, "BeginEdit", &result, args, 2) && result.IsBool() && result.GetBool();
    }

    std::optional<std::u16string> EndEdit(RE::GFxMovieView* a_movie)
    {
        RE::GFxValue result;
        if (!Call(a_movie, "EndEdit", &result, nullptr, 0) || !(result.IsString() || result.IsStringW())) {
            return std::nullopt;
        }
        return ToU16(result);
    }

    void InsertText(RE::GFxMovieView* a_movie, std::u16string_view a_text)
    {
        const std::string utf8 = core::ToUtf8(a_text);
        RE::GFxValue      arg;
        arg.SetString(utf8.c_str());
        RE::GFxValue result;
        Call(a_movie, "InsertText", &result, &arg, 1);
    }

    void EditKey(RE::GFxMovieView* a_movie, RE::GFxKey::Code a_key)
    {
        RE::GFxValue arg;
        arg.SetNumber(static_cast<double>(a_key));
        RE::GFxValue result;
        Call(a_movie, "EditKey", &result, &arg, 1);
    }

    void SetFocus(RE::GFxMovieView* a_movie, bool a_focus)
    {
        if (a_movie) {
            a_movie->HandleEvent(RE::GFxEvent(a_focus ? RE::GFxEvent::EventType::kSetFocus : RE::GFxEvent::EventType::kKillFocus));
        }
    }

    void SendKey(RE::GFxMovieView* a_movie, RE::GFxKey::Code a_key, bool a_down)
    {
        if (!a_movie) {
            return;
        }
        const RE::GFxKeyEvent event(a_down ? RE::GFxEvent::EventType::kKeyDown : RE::GFxEvent::EventType::kKeyUp,
            a_key, 0, 0, RE::GFxSpecialKeysState{});
        a_movie->HandleEvent(event);
    }

    void SendChar(RE::GFxMovieView* a_movie, std::uint32_t a_char)
    {
        if (a_movie) {
            a_movie->HandleEvent(RE::GFxCharEvent(RE::GFxEvent::EventType::kCharEvent, a_char));
        }
    }
}
