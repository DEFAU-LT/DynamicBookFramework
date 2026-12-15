#pragma once

// Dynamic Book Framework 2 - public API for SKSE plugins.
// Copy this one header into your plugin; no library or other header is needed.
//
//     #include "DynamicBookFrameworkAPI.h"
//
//     // in your SKSE message listener, at kPostPostLoad (or later; not kPostLoad, the framework
//     // starts answering during kPostLoad):
//     DBF_API::Request request;
//     SKSE::GetMessagingInterface()->Dispatch(DBF_API::kRequestMessage, &request, sizeof(request),
//                                             DBF_API::kPluginName);
//     if (auto* dbf = request.api) {  // nullptr: not installed, or older than this header
//         dbf->AppendText(journalID, "<p>Day 3. The road to Whiterun.</p>");
//     }
//
// Text is book HTML, UTF-8: the format of book descriptions in the Creation Kit (<p align>, <font
// face size color>, <b> <i> <u>, <img src width height>, [pagebreak]). Reading gives back the same
// format, with vanilla font names.
//
// Threads: every function may be called from any thread. Changes to the book that is open on screen
// are applied by the game's main thread on its next frame; changes to other books are immediate.
// Pages are 0-based and count single pages (a spread shows two). Versioned: within major version 1
// only additions are made, at the end of the interface.

#include <cstddef>
#include <cstdint>

namespace DBF_API
{
    inline constexpr std::uint32_t kVersion = 7;  // 2: KeepFillHints, 3: page pictures, 4: book codex, 5: marks with their own fonts, 6: SetBookCodex2, 7: picture layers
    inline constexpr const char*   kPluginName = "DynamicBookFramework";
    inline constexpr std::uint32_t kRequestMessage = 0x44424632;  // 'DBF2'

    class IFramework1;

    // Sent with SKSE's messaging interface; answered before Dispatch returns.
    struct Request
    {
        std::uint32_t version{ kVersion };  // the version your code was written for
        IFramework1*  api{ nullptr };       // filled in by Dynamic Book Framework
    };

    // A letter drawn on a page picture (version 3), in the picture's own pixels.
    struct PageMark
    {
        float         x{ 0 };
        float         y{ 0 };
        float         width{ 0 };
        float         height{ 0 };
        std::uint32_t letter{ 0 };  // Unicode (BMP)
    };

    // A letter drawn on a page picture in a font and colour of its own (version 5).
    struct PageMark2
    {
        float         x{ 0 };
        float         y{ 0 };
        float         width{ 0 };
        float         height{ 0 };
        std::uint32_t letter{ 0 };          // Unicode (BMP)
        std::int32_t  font{ 0 };            // index into the fonts given with the picture
        std::uint32_t color{ 0xFFFFFFFF };  // 0xRRGGBB; 0xFFFFFFFF: the picture's colour
    };

    // An image drawn over a page picture (version 7): a_image (as ShowPagePicture's) fitted into the
    // rectangle x, y, width, height, in the picture's own pixels; layers are drawn in order, then the marks.
    struct PictureLayer
    {
        const char* image{ nullptr };
        float       x{ 0 };
        float       y{ 0 };
        float       width{ 0 };
        float       height{ 0 };
    };

    enum class Access : std::int32_t
    {
        kDefault = -1,  // no per-book setting: the player's ini decides
        kEditable = 0,  // change anything
        kAppend = 1,    // the book's original text is locked; writing after it is allowed
        kReadOnly = 2,
    };

    enum class Event : std::int32_t
    {
        kBookOpened,
        kBookClosed,
        kWritingStarted,
        kWritingStopped,
        kBookChanged,       // the player changed the book (sent when writing stops; not for API changes)
        kBookmarksChanged,  // a bookmark was added or removed
        kFillEnter,         // fill-in: the player pressed Enter with letters typed (judge them)
        kFillDone,          // fill-in: Enter with every blank solved (finish the puzzle)
    };

    // Called on the game's main thread. The same events reach Papyrus as mod events named
    // "DBF_BookOpened", "DBF_BookClosed", "DBF_WritingStarted", "DBF_WritingStopped",
    // "DBF_BookChanged", "DBF_BookmarksChanged", "DBF_FillEnter", "DBF_FillDone" (sender: the book).
    using Listener = void (*)(Event a_event, std::uint32_t a_book, void* a_user);

    class IFramework1
    {
    public:
        [[nodiscard]] virtual std::uint32_t Version() const = 0;

        // --- book text (a_book: FormID of a book form) ---------------------------------------
        // Copies the text into a_out (NUL-terminated, cut to a_size) and returns its full length in
        // bytes without the NUL: call with a_out = nullptr first to get the size. 0 = not a book.
        virtual std::size_t GetText(std::uint32_t a_book, char* a_out, std::size_t a_size) const = 0;
        virtual std::size_t GetPlainText(std::uint32_t a_book, char* a_out, std::size_t a_size) const = 0;
        // false: not a book.
        virtual bool SetText(std::uint32_t a_book, const char* a_html) = 0;
        // Adds to the end of the book, as a new paragraph when the book does not end with one.
        virtual bool AppendText(std::uint32_t a_book, const char* a_html) = 0;
        // Back to the book's original text.
        virtual bool               ResetBook(std::uint32_t a_book) = 0;
        [[nodiscard]] virtual bool IsEdited(std::uint32_t a_book) const = 0;

        // --- who may write (stored in the save game) -------------------------------------------
        [[nodiscard]] virtual Access GetAccess(std::uint32_t a_book) const = 0;  // the per-book setting
        virtual bool                 SetAccess(std::uint32_t a_book, Access a_access) = 0;
        // The player can write in it now (per-book setting, else the ini; hardcore mode still writes).
        [[nodiscard]] virtual bool CanWrite(std::uint32_t a_book) const = 0;

        // --- the open book ---------------------------------------------------------------------
        [[nodiscard]] virtual std::uint32_t GetOpenBook() const = 0;  // 0 = none
        [[nodiscard]] virtual bool          IsWriting() const = 0;
        [[nodiscard]] virtual std::int32_t  GetPage() const = 0;       // left page of the spread, -1 = none
        [[nodiscard]] virtual std::int32_t  GetPageCount() const = 0;  // -1 = none
        // Turns the open book to a page, with the normal page-turn animation (stops writing).
        virtual bool TurnToPage(std::int32_t a_page) = 0;
        virtual bool StartWriting() = 0;
        virtual bool StopWriting() = 0;

        // --- bookmarks (stored in the save game) -------------------------------------------------
        // A bookmark marks a passage of text, so it stays with it when pages move. Sorted by position
        // in the book; indexes change when bookmarks are added or removed.
        [[nodiscard]] virtual std::int32_t GetBookmarkCount(std::uint32_t a_book) const = 0;
        // Copies the label like GetText (returns its length). a_page: the page it is on when the book
        // is open, else -1. a_color: 0xRRGGBB, 0 = your default. Pointers may be nullptr.
        virtual std::size_t GetBookmark(std::uint32_t a_book, std::int32_t a_index, char* a_label, std::size_t a_size, std::int32_t* a_page,
            std::uint32_t* a_color) const = 0;
        // Marks a page of the open book (a_page -1: the left page of the spread). A page that already
        // has a bookmark keeps it. Returns the bookmark's index, -1: the book is not open.
        virtual std::int32_t AddBookmark(std::uint32_t a_book, std::int32_t a_page, const char* a_label, std::uint32_t a_color) = 0;
        virtual bool         RemoveBookmark(std::uint32_t a_book, std::int32_t a_index) = 0;
        // Turns the open book to a bookmark (page-turn animation).
        virtual bool GoToBookmark(std::int32_t a_index) = 0;

        // --- creating books ----------------------------------------------------------------------
        // MAIN THREAD ONLY (an SKSE task). A new, empty book that looks like a_template (a book form:
        // model, weight, value, sounds, keywords, tome or note), titled a_title (UTF-8). It belongs to
        // the save game: kept by the game's save, restored by the framework on load, never removed.
        // Returns its FormID (0xFF......), or 0. Add it to an inventory yourself (AddObjectToContainer).
        virtual std::uint32_t      CreateBook(std::uint32_t a_template, const char* a_title) = 0;
        virtual bool               SetBookTitle(std::uint32_t a_book, const char* a_title) = 0;  // created books only, main thread
        [[nodiscard]] virtual bool IsCreatedBook(std::uint32_t a_book) const = 0;

        // --- fill-in-the-blanks (puzzles; docs/Design.md 10g), MAIN THREAD ONLY -------------------
        // Shows a_html on the open book a_book; every '_' is a blank the player types into (letters
        // arrive upper case, drawn in a_letterFont, e.g. "$HandwrittenFont"; nullptr: the blank's
        // font). Nothing shown is saved into the book. Keys go to the blanks until FinishFill.
        // On Enter you get kFillEnter: read GetFillTyped, call JudgeFill (one bool per typed letter:
        // right ones stay, wrong ones vanish), optionally ShowFillHints (shown until the player types
        // again). With every blank solved, Enter sends kFillDone. Slots are numbered in reading order.
        // A page that fits on one book page is centred vertically. Tip: give the blanks some letter
        // spacing (<font letterspacing='4'>) or they run together into one line.
        virtual bool               BeginFill(std::uint32_t a_book, const char* a_html, const char* a_letterFont) = 0;
        [[nodiscard]] virtual std::int32_t GetFillSlotCount() const = 0;  // -1: no fill-in
        virtual bool               RevealFill(std::int32_t a_slot, std::uint32_t a_letter) = 0;  // given, solved
        // Copies up to a_max typed guesses (slot, letter); returns how many there are.
        virtual std::int32_t GetFillTyped(std::int32_t* a_slots, std::uint32_t* a_letters, std::int32_t a_max) const = 0;
        virtual bool         JudgeFill(const bool* a_right, std::int32_t a_count) = 0;
        virtual bool         ShowFillHints(const std::int32_t* a_slots, const std::uint32_t* a_letters, std::int32_t a_count) = 0;
        [[nodiscard]] virtual bool IsFillComplete() const = 0;
        // Ends it: a_keepHtml becomes the book's stored text (saved with the game), nullptr: the book
        // shows its own text again.
        virtual bool FinishFill(const char* a_keepHtml) = 0;

        // --- events ----------------------------------------------------------------------------
        virtual void AddListener(Listener a_listener, void* a_user) = 0;
        virtual void RemoveListener(Listener a_listener, void* a_user) = 0;

        // --- version 2 ---------------------------------------------------------------------------
        // Fill-in, MAIN THREAD ONLY: hints that stay shown (faded ink) until their blank is solved;
        // typing does not clear them (ShowFillHints' last only until the next letter). Adds to the
        // ones already kept. An easier mode: a found letter's other places stay visible.
        virtual bool KeepFillHints(const std::int32_t* a_slots, const std::uint32_t* a_letters, std::int32_t a_count) = 0;

        // --- version 3 ---------------------------------------------------------------------------
        // Page pictures, MAIN THREAD ONLY, on the open book: a_image (a texture path the game can
        // load, e.g. "Textures/Interface/MyMod/Key.png"; a_width x a_height pixels) fitted into a page
        // of the spread (a_side 0: left, or the note's page; 1: right), drawn over its text, with
        // a_marks: letters written in a_font (a font name, e.g. "$HandwrittenFont"; nullptr: the
        // handwriting) and a_color (0xRRGGBB) into their spots. a_backdrop: on a sheet of paper (a note
        // laid on the page). Shown until hidden, the page turns or the book closes; nothing is saved.
        virtual bool ShowPagePicture(std::int32_t a_side, const char* a_image, float a_width, float a_height, const PageMark* a_marks,
            std::int32_t a_count, const char* a_font, std::uint32_t a_color, bool a_backdrop) = 0;
        // -1: every page. While a page note is there (it shows the right page), the picture stays until the note has left.
        virtual bool               HidePagePicture(std::int32_t a_side) = 0;  // -1: every page
        [[nodiscard]] virtual bool HasPagePicture(std::int32_t a_side) const = 0;

        // A note model laid on the open book's right page, swinging on and off (MAIN/UI THREAD): a_model the
        // model a note shows when read (its inventory model, e.g. Clutter\\Books\\Note01\\Note01.nif). Its paper
        // shows the right page: draw on it with ShowPagePicture(1, ...). a_texture: unused, pass nullptr
        // (kept so v3 callers still build). Gone when the book closes.
        virtual bool               ShowPageNote(const char* a_model, const char* a_texture) = 0;
        virtual bool               HidePageNote() = 0;
        [[nodiscard]] virtual bool HasPageNote() const = 0;

        // --- version 4 ---------------------------------------------------------------------------
        // Codices, MAIN/UI THREAD, on the open book: notes that show a picture, browsed with the
        // player's notes (Shift+click) on whatever book is open, laid on either page. a_id: your name
        // for it (e.g. a script). a_model: the note model it shows (a book's inventory model); its paper
        // shows a_image with a_marks, as ShowPagePicture. a_relevant: first in the list (e.g. a puzzle's
        // own codex). Set again (same id): updated, redrawn if shown (a letter learned). Forgotten when
        // the book closes: set them on kBookOpened. False: no book open.
        virtual bool SetBookCodex(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height,
            const PageMark* a_marks, std::int32_t a_count, const char* a_font, std::uint32_t a_color, bool a_relevant) = 0;
        virtual bool RemoveBookCodex(const char* a_id) = 0;  // nullptr: all of them

        // --- version 5 ---------------------------------------------------------------------------
        // ShowPagePicture with letters in several fonts (e.g. a script's glyph and its Latin letter):
        // each mark names one of a_fonts (font names, e.g. "$MageScriptFont", "$HandwrittenFont") and
        // may have its own colour. MAIN THREAD ONLY.
        virtual bool ShowPagePicture2(std::int32_t a_side, const char* a_image, float a_width, float a_height, const PageMark2* a_marks,
            std::int32_t a_count, const char* const* a_fonts, std::int32_t a_fontCount, std::uint32_t a_color, bool a_backdrop) = 0;

        // --- version 6 ---------------------------------------------------------------------------
        // SetBookCodex with letters in several fonts (PageMark2, as ShowPagePicture2). MAIN/UI THREAD.
        virtual bool SetBookCodex2(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height,
            const PageMark2* a_marks, std::int32_t a_count, const char* const* a_fonts, std::int32_t a_fontCount, std::uint32_t a_color,
            bool a_relevant) = 0;

        // --- version 7 ---------------------------------------------------------------------------
        // ShowPagePicture2 and SetBookCodex2 with layers: images placed over the picture (a drawing
        // made of parts, e.g. a page of notes and a figure set into it). MAIN/UI THREAD.
        virtual bool ShowPagePicture3(std::int32_t a_side, const char* a_image, float a_width, float a_height, const PictureLayer* a_layers,
            std::int32_t a_layerCount, const PageMark2* a_marks, std::int32_t a_count, const char* const* a_fonts, std::int32_t a_fontCount,
            std::uint32_t a_color, bool a_backdrop) = 0;
        virtual bool SetBookCodex3(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height,
            const PictureLayer* a_layers, std::int32_t a_layerCount, const PageMark2* a_marks, std::int32_t a_count, const char* const* a_fonts,
            std::int32_t a_fontCount, std::uint32_t a_color, bool a_relevant) = 0;

    protected:
        ~IFramework1() = default;
    };
}
