#include "engine/Flash.h"

// <windows.h> turns LoadImage into LoadImageW; the image loader's LoadImage is meant here.
#ifdef LoadImage
#    undef LoadImage
#endif

#include <set>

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

    // The game shows an <img src='img://...'> only if the image was registered with its image loader,
    // which BookMenu::PreloadImagesFromText (AE 51055, called by SendBookText) does for the images in
    // a book's own text, for as long as the book is open. A picture we add later: the same call with
    // just its tag, every time (cheap; the menu frees them on close). Only PNG is registered under
    // its path (LoadPNG); a DDS goes in under its texture's own name, which the img:// path misses.
    void PreloadImage(const std::string& a_src)
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) {
            return;
        }
        const auto menu = ui->GetMenu<RE::BookMenu>();
        if (!menu || REL::Module::IsVR()) {
            return;  // VR: not looked at
        }
        // registers the image with the game's image loader under the path the page asks for
        // (BookMenu::PreloadImagesFromText, AE 51055, SE 50124 by the SE<->AE ID map; docs/Design.md 10j)
        static const REL::Relocation<std::uintptr_t> fn{ REL::ID(REL::Module::IsAE() ? 51055u : 50124u) };
        static const bool looksRight = [] {
            // both start with `test r8d, r8d` (no text: nothing to do); anything else: not called
            const auto* code = reinterpret_cast<const std::uint8_t*>(fn.address());
            const bool  ok = code[0] == 0x45 && code[1] == 0x85 && code[2] == 0xC0;
            if (!ok) {
                logger::warn("Images: the game's image preloader was not recognised in this game version; pictures in books are off");
            }
            return ok;
        }();
        if (!looksRight) {
            return;
        }
        // the function edits the text (quotes); a name with an apostrophe would end a '...' value early
        std::string tag = a_src.find('\'') == std::string::npos ? "<img src='" + a_src + "'>" : "<img src=\"" + a_src + "\">";
        using func_t = void(RE::BookMenu*, char*, std::uint32_t);
        static REL::Relocation<func_t> preload{ fn.address() };
        preload(menu.get(), tag.data(), static_cast<std::uint32_t>(tag.size()));
        auto* manager = RE::BSScaleformManager::GetSingleton();
        auto* loader = manager ? manager->imageLoader.get() : nullptr;
        if (auto* found = loader ? loader->LoadImage(a_src.c_str()) : nullptr) {
            found->Release();
        } else {
            logger::warn("Image {}: not found by the game's image loader (missing file?)", a_src);
        }
    }

    bool ShowPicture(RE::GFxMovieView* a_movie, std::size_t a_slot, const std::string& a_image, float a_width, float a_height,
        const std::string& a_marks, const std::string& a_font, std::uint32_t a_color, bool a_backdrop)
    {
        // "base|layer@x,y,w,h|...": every image registered with the loader (book.swf draws the layers)
        for (std::size_t start = 0; start <= a_image.size();) {
            const auto end = std::min(a_image.find('|', start), a_image.size());
            const auto part = a_image.substr(start, end - start);
            if (const auto at = part.find('@'); !part.empty()) {
                PreloadImage(part.substr(0, at));
            }
            start = end + 1;
        }
        RE::GFxValue args[8];
        args[0].SetNumber(static_cast<double>(a_slot));
        args[1].SetString(a_image.c_str());  // unmanaged is fine: Invoke is synchronous
        args[2].SetNumber(a_width);
        args[3].SetNumber(a_height);
        args[4].SetString(a_marks.c_str());
        args[5].SetString(a_font.c_str());
        args[6].SetNumber(static_cast<double>(a_color));
        args[7].SetBoolean(a_backdrop);
        RE::GFxValue result;
        return Call(a_movie, "ShowPicture", &result, args, 8) && result.IsBool() && result.GetBool();
    }

    bool HidePicture(RE::GFxMovieView* a_movie, int a_slot)
    {
        RE::GFxValue args[2];
        args[0].SetNumber(a_slot);
        args[1].SetBoolean(true);  // a sheet slides away
        RE::GFxValue result;
        return Call(a_movie, "HidePicture", &result, args, 2);
    }

    bool HasPicture(RE::GFxMovieView* a_movie, std::size_t a_slot)
    {
        RE::GFxValue arg;
        arg.SetNumber(static_cast<double>(a_slot));
        RE::GFxValue result;
        return Call(a_movie, "HasPicture", &result, &arg, 1) && result.IsBool() && result.GetBool();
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

    bool SetFormat(RE::GFxMovieView* a_movie, const char* a_kind, const char* a_value)
    {
        RE::GFxValue args[2];
        args[0].SetString(a_kind);
        args[1].SetString(a_value);
        RE::GFxValue result;
        Call(a_movie, "SetFormat", &result, args, 2);
        return result.IsBool() && result.GetBool();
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

    void SendChar(RE::GFxMovieView* a_movie, std::uint32_t a_char)
    {
        if (a_movie) {
            a_movie->HandleEvent(RE::GFxCharEvent(RE::GFxEvent::EventType::kCharEvent, a_char));
        }
    }

    std::optional<std::size_t> CharAtPoint(RE::GFxMovieView* a_movie, std::size_t a_slot, float a_u, float a_v, bool a_log, bool a_charUnder)
    {
        // the stage's visible rectangle: what the game shows on the page
        auto        vr = a_movie ? a_movie->GetVisibleFrameRect() : RE::GRectF{};
        const auto* def = a_movie ? a_movie->GetMovieDef() : nullptr;
        const float stageW = def ? def->GetWidth() : 0.0f;
        if (stageW > 0.0f && vr.right - vr.left > stageW * 8.0f) {
            vr.left /= 20.0f;  // in twips
            vr.top /= 20.0f;
            vr.right /= 20.0f;
            vr.bottom /= 20.0f;
        }
        RE::GFxValue args[9];
        args[0].SetNumber(static_cast<double>(a_slot));
        args[1].SetNumber(a_u);
        args[2].SetNumber(a_v);
        args[3].SetBoolean(a_log);
        args[4].SetBoolean(a_charUnder);
        args[5].SetNumber(vr.left);
        args[6].SetNumber(vr.top);
        args[7].SetNumber(vr.right - vr.left);
        args[8].SetNumber(vr.bottom - vr.top);
        RE::GFxValue result;
        if (!Call(a_movie, "CharAtPoint", &result, args, 9) || !result.IsNumber() || result.GetNumber() < 0) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(result.GetNumber());
    }

    void SelectRange(RE::GFxMovieView* a_movie, std::size_t a_anchor, std::size_t a_caret)
    {
        RE::GFxValue args[2];
        args[0].SetNumber(static_cast<double>(a_anchor));
        args[1].SetNumber(static_cast<double>(a_caret));
        Call(a_movie, "SelectRange", nullptr, args, 2);
    }

    void SelectWord(RE::GFxMovieView* a_movie, std::size_t a_at)
    {
        RE::GFxValue arg;
        arg.SetNumber(static_cast<double>(a_at));
        Call(a_movie, "SelectWord", nullptr, &arg, 1);
    }
}
