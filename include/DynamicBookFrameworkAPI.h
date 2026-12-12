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
    inline constexpr std::uint32_t kVersion = 1;
    inline constexpr const char*   kPluginName = "DynamicBookFramework";
    inline constexpr std::uint32_t kRequestMessage = 0x44424632;  // 'DBF2'

    class IFramework1;

    // Sent with SKSE's messaging interface; answered before Dispatch returns.
    struct Request
    {
        std::uint32_t version{ kVersion };  // the version your code was written for
        IFramework1*  api{ nullptr };       // filled in by Dynamic Book Framework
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
    };

    // Called on the game's main thread. The same events reach Papyrus as mod events named
    // "DBF_BookOpened", "DBF_BookClosed", "DBF_WritingStarted", "DBF_WritingStopped",
    // "DBF_BookChanged", "DBF_BookmarksChanged" (sender: the book).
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

        // --- events ----------------------------------------------------------------------------
        virtual void AddListener(Listener a_listener, void* a_user) = 0;
        virtual void RemoveListener(Listener a_listener, void* a_user) = 0;

    protected:
        ~IFramework1() = default;
    };
}
