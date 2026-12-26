#pragma once

// C++ -> book.swf calls. Every function here Invokes ActionScript, so call them only from
// a UI task or from BookMenu::ProcessMessage - never from inside a Scaleform native callback.
// The AS side lives in swf/src/BookMenu.as.

#include "core/BookModel.h"
#include "core/Html.h"

namespace engine::Flash
{
    // book.swf movie of the open Book Menu, or nullptr.
    RE::GFxMovieView* BookMovie();

    // Measurer backed by BookMenu.MeasurePage: the page HTML goes into the hidden reference field
    // (exact vanilla layout) and Flash reports how many characters fit.
    core::Measurer MakeMeasurer(RE::GFxMovieView* a_movie, const core::ExportOptions& a_options);

    // Book pulls GetSlotText(i) for the 4 render-target slots.
    void RefreshSlots(RE::GFxMovieView* a_movie);
    // The game's image loader learns a picture (img://...), until the book closes. UI thread, book open.
    void PreloadImage(const std::string& a_src);
    // Page pictures (API v3). a_marks: "x,y,w,h,code;..." in the picture's pixels.
    bool ShowPicture(RE::GFxMovieView* a_movie, std::size_t a_slot, const std::string& a_image, float a_width, float a_height,
        const std::string& a_marks, const std::string& a_font, std::uint32_t a_color, bool a_backdrop);
    bool HidePicture(RE::GFxMovieView* a_movie, int a_slot);  // -1: all
    bool HasPicture(RE::GFxMovieView* a_movie, std::size_t a_slot);

    // Makes slot a_slot an input field with the caret at a_caretChars (Flash characters).
    // a_pageChars = characters of the page (Flash may hold one more: the paragraph it closes).
    bool BeginEdit(RE::GFxMovieView* a_movie, std::size_t a_slot, std::size_t a_caretChars, std::size_t a_pageChars);

    // Turns the edit field back into a display field and returns what it holds:
    // html = TextField.htmlText (formatting), text = TextField.text (the characters, authoritative).
    struct EditedPage
    {
        std::u16string html;
        std::u16string text;
        std::size_t    caret{ 0 };  // Flash characters from the start of the page
        std::size_t    selectionBegin{ 0 };
        std::size_t    selectionEnd{ 0 };
    };
    // text has the characters Flash added after the page already removed.
    std::optional<EditedPage> EndEdit(RE::GFxMovieView* a_movie);
    // Same, without ending the edit (undo checkpoints, copy).
    std::optional<EditedPage> PeekEdit(RE::GFxMovieView* a_movie);
    void                      SelectAll(RE::GFxMovieView* a_movie);

    // Inserts text at the caret of the edit field (replaces the selection).
    void InsertText(RE::GFxMovieView* a_movie, std::u16string_view a_text);

    // Bold / italic / underline / scratch on the selection, or for what is typed next.
    void ToggleFormat(RE::GFxMovieView* a_movie, const char* a_kind);
    bool SetFormat(RE::GFxMovieView* a_movie, const char* a_kind, const char* a_value);  // book.swf SetFormat

    // Enter: starts a new paragraph (an empty new paragraph gets the normal book style).
    void InsertParagraph(RE::GFxMovieView* a_movie);

    // Caret movement / selection / deletion inside the edit field (AS: BookMenu.EditKey).
    void EditKey(RE::GFxMovieView* a_movie, RE::GFxKey::Code a_key, bool a_shift);

    // Raw input for the focused edit field.
    void SetFocus(RE::GFxMovieView* a_movie, bool a_focus);
    void SendChar(RE::GFxMovieView* a_movie, std::uint32_t a_char);

    // Mouse: the caret position (Flash characters) nearest to a point of slot a_slot's page, the point
    // given as 0..1 across the page's text field. a_log: write the coordinates (calibration).
    std::optional<std::size_t> CharAtPoint(RE::GFxMovieView* a_movie, std::size_t a_slot, float a_u, float a_v, bool a_log,
        bool a_charUnder = false);  // a_charUnder: the character under the point, not the nearest caret
    void                       SelectRange(RE::GFxMovieView* a_movie, std::size_t a_anchor, std::size_t a_caret);  // edit field
    void                       SelectWord(RE::GFxMovieView* a_movie, std::size_t a_at);                         // edit field

    // GFxValue string (UTF-8 or wide) -> UTF-16.
    std::u16string ToU16(const RE::GFxValue& a_value);
}
