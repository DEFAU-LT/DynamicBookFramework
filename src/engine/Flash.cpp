#include "engine/Flash.h"

#include "core/Html.h"
#include "core/Utf.h"

namespace engine::Flash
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

    core::Measurer MakeMeasurer(RE::GFxMovieView* a_movie, const core::ExportOptions& a_options)
    {
        return [a_movie, a_options](const core::RichText& a_doc, std::size_t a_start, std::size_t a_length) -> std::size_t {
            const std::string html = core::ToUtf8(core::ExportHtml(a_doc, a_start, a_start + a_length, a_options));
            RE::GFxValue      arg;
            arg.SetString(html.c_str());  // unmanaged is fine: Invoke is synchronous
            RE::GFxValue result;
            if (!Call(a_movie, "MeasurePage", &result, &arg, 1) || !result.IsArray() || result.GetArraySize() < 2) {
                return a_length;  // no layout available: one page per chunk
            }
            RE::GFxValue fit, flashLength;
            result.GetElement(0, &fit);
            result.GetElement(1, &flashLength);
            const auto chunk = std::u16string_view(a_doc.text).substr(a_start, a_length);

            // Sanity check: Flash must hold exactly our characters (+1 for the paragraph it closes).
            const auto expected = core::CountCodePoints(chunk);
            const auto actual = flashLength.IsNumber() ? static_cast<std::size_t>(flashLength.GetNumber()) : 0;
            if (actual != expected && actual != expected + 1) {
                static int warnings = 0;
                if (warnings++ < 5) {
                    logger::warn("MeasurePage: Flash holds {} characters, expected {} (page layout may drift)", actual, expected);
                }
            }
            const double chars = fit.IsNumber() ? fit.GetNumber() : 0;
            if (chars <= 0) {
                return 0;
            }
            // Flash counts characters, the model counts UTF-16 units.
            return core::CodePointsToUnits(chunk, static_cast<std::size_t>(chars));
        };
    }

    void RefreshSlots(RE::GFxMovieView* a_movie)
    {
        RE::GFxValue result;
        Call(a_movie, "RefreshSlots", &result, nullptr, 0);
    }

    bool BeginEdit(RE::GFxMovieView* a_movie, std::size_t a_slot, std::size_t a_caretChars, std::size_t a_pageChars)
    {
        RE::GFxValue args[3];
        args[0].SetNumber(static_cast<double>(a_slot));
        args[1].SetNumber(static_cast<double>(a_caretChars));
        args[2].SetNumber(static_cast<double>(a_pageChars));
        RE::GFxValue result;
        return Call(a_movie, "BeginEdit", &result, args, 3) && result.IsBool() && result.GetBool();
    }

    namespace
    {
        std::size_t Index(const RE::GFxValue& a_array, std::uint32_t a_i)
        {
            RE::GFxValue v;
            if (a_array.GetArraySize() > a_i && a_array.GetElement(a_i, &v) && v.IsNumber() && v.GetNumber() > 0) {
                return static_cast<std::size_t>(v.GetNumber());
            }
            return 0;
        }

        // [htmlText, text, caret, extra, selectionBegin, selectionEnd] from BookMenu.PageState
        std::optional<EditedPage> ReadPageState(const RE::GFxValue& a_result)
        {
            if (!a_result.IsArray() || a_result.GetArraySize() < 2) {
                return std::nullopt;
            }
            RE::GFxValue html, text;
            a_result.GetElement(0, &html);
            a_result.GetElement(1, &text);
            EditedPage page{ ToU16(html), ToU16(text) };

            // drop what Flash added after the page (its closing paragraph), if it is still there
            std::size_t trailing = Index(a_result, 3);
            while (trailing-- > 0 && !page.text.empty() && (page.text.back() == u'\r' || page.text.back() == u'\n')) {
                page.text.pop_back();
            }
            const auto length = page.text.size();
            page.caret = std::min(Index(a_result, 2), length);
            page.selectionBegin = std::min(Index(a_result, 4), length);
            page.selectionEnd = std::min(std::max(Index(a_result, 5), page.selectionBegin), length);
            return page;
        }
    }

    std::optional<EditedPage> EndEdit(RE::GFxMovieView* a_movie)
    {
        RE::GFxValue result;
        if (!Call(a_movie, "EndEdit", &result, nullptr, 0)) {
            return std::nullopt;
        }
        return ReadPageState(result);
    }

    std::optional<EditedPage> PeekEdit(RE::GFxMovieView* a_movie)
    {
        RE::GFxValue result;
        if (!Call(a_movie, "PeekEdit", &result, nullptr, 0)) {
            return std::nullopt;
        }
        return ReadPageState(result);
    }

    void SelectAll(RE::GFxMovieView* a_movie)
    {
        RE::GFxValue result;
        Call(a_movie, "SelectAll", &result, nullptr, 0);
    }

    void InsertText(RE::GFxMovieView* a_movie, std::u16string_view a_text)
    {
        const std::string utf8 = core::ToUtf8(a_text);
        RE::GFxValue      arg;
        arg.SetString(utf8.c_str());
        RE::GFxValue result;
        Call(a_movie, "InsertText", &result, &arg, 1);
    }

    void EditKey(RE::GFxMovieView* a_movie, RE::GFxKey::Code a_key, bool a_shift)
    {
        RE::GFxValue args[2];
        args[0].SetNumber(static_cast<double>(a_key));
        args[1].SetBoolean(a_shift);
        RE::GFxValue result;
        Call(a_movie, "EditKey", &result, args, 2);
    }

    void ToggleFormat(RE::GFxMovieView* a_movie, const char* a_kind)
    {
        RE::GFxValue arg;
        arg.SetString(a_kind);
        RE::GFxValue result;
        Call(a_movie, "ToggleFormat", &result, &arg, 1);
    }

    void InsertParagraph(RE::GFxMovieView* a_movie)
    {
        RE::GFxValue result;
        Call(a_movie, "InsertParagraph", &result, nullptr, 0);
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
