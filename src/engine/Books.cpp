#include "engine/Books.h"

#include "Settings.h"
#include "core/Html.h"
#include "core/Utf.h"
#include "engine/BookSession.h"
#include "engine/CreatedBooks.h"
#include "engine/Events.h"
#include "engine/FailSound.h"
#include "engine/Storage.h"

namespace engine::Books
{
    namespace
    {
        RE::TESObjectBOOK* Lookup(RE::FormID a_book) { return a_book ? RE::TESForm::LookupByID<RE::TESObjectBOOK>(a_book) : nullptr; }

        // true: the book is open and the change goes through the session (main thread, next frame)
        template <class Fn>
        bool ThroughSession(RE::FormID a_book, Fn a_fn)
        {
            if (BookSession::Get().OpenBook() != a_book) {
                return false;
            }
            SKSE::GetTaskInterface()->AddUITask(std::move(a_fn));
            return true;
        }
    }

    bool IsBook(RE::FormID a_book) { return Lookup(a_book) != nullptr; }

    namespace
    {
        // A closed book's text changed in Storage: its bookmarks move with the text.
        void FollowStored(RE::FormID a_book, const std::u16string& a_before, const std::u16string& a_after)
        {
            if (auto marks = Storage::FindBookmarks(a_book); !marks.empty() && a_before != a_after) {
                core::FollowEdit(marks, a_before, a_after);
                Storage::SetBookmarks(a_book, std::move(marks));
            }
        }

        void SendBookmarksChanged(RE::FormID a_book)
        {
            SKSE::GetTaskInterface()->AddUITask([a_book] { Events::Send(DBF_API::Event::kBookmarksChanged, a_book); });
        }
    }

    RE::FormID CreateBook(RE::FormID a_template, std::string_view a_title)
    {
        const auto* look = a_template ? Lookup(a_template) : nullptr;
        if (a_template && !look) {
            logger::warn("CreateBook: {:08X} is not a book", a_template);
            return 0;
        }
        auto* book = CreatedBooks::Create(look, a_title);
        if (!book) {
            return 0;
        }
        Storage::Set(book->GetFormID(), core::RichText{});  // its text is ours from the start
        return book->GetFormID();
    }

    std::optional<core::RichText> Original(RE::FormID a_book)
    {
        auto* book = Lookup(a_book);
        if (!book) {
            return std::nullopt;
        }
        if (CreatedBooks::IsCreated(a_book)) {
            return core::RichText{};  // created blank; it has no text in any plugin
        }
        RE::BSString description;
        book->GetDescription(description, nullptr);
        const char* text = description.c_str();
        return core::ImportHtml(core::ToUtf16(text ? text : ""));
    }

    std::optional<core::RichText> Current(RE::FormID a_book)
    {
        if (!IsBook(a_book)) {
            return std::nullopt;
        }
        if (auto stored = Storage::Find(a_book)) {
            return stored;
        }
        return Original(a_book);
    }

    core::Access AccessFor(RE::FormID a_book, const core::RichText& a_original, bool* a_byMod)
    {
        const auto byMod = Storage::FindAccess(a_book);
        if (a_byMod) {
            *a_byMod = byMod.has_value();
        }
        if (byMod) {
            return *byMod;
        }
        return core::HasWriting(a_original) ? static_cast<core::Access>(Settings::Get().loreBooks) : core::Access::kFull;
    }

    void AppendParagraphs(core::RichText& a_doc, const core::RichText& a_more)
    {
        if (core::HasWriting(a_doc) && !core::IsTerminator(a_doc.text.back())) {
            a_doc.AppendTerminator(core::kParagraph, a_doc.ParagraphAlignAt(a_doc.Size()));
        }
        a_doc.Replace(a_doc.Size(), a_doc.Size(), a_more);
    }

    bool SetText(RE::FormID a_book, core::RichText a_doc)
    {
        if (!IsBook(a_book)) {
            return false;
        }
        const bool open = BookSession::Get().OpenBook() == a_book;
        if (!open) {
            const auto before = Current(a_book);
            FollowStored(a_book, before ? before->text : std::u16string{}, a_doc.text);
        }
        Storage::Set(a_book, a_doc);  // readable at once; the open book follows on the main thread
        ThroughSession(a_book, [a_book, doc = std::move(a_doc)]() mutable {
            if (!BookSession::Get().ReplaceDocument(a_book, [&](core::RichText& a_current) { a_current = std::move(doc); })) {
                Storage::Set(a_book, std::move(doc));  // closed in the meantime
            }
        });
        return true;
    }

    bool Append(RE::FormID a_book, core::RichText a_more)
    {
        if (!IsBook(a_book)) {
            return false;
        }
        const auto appendStored = [a_book](const core::RichText& a_text) {
            if (auto doc = Current(a_book)) {
                const auto before = doc->text;
                AppendParagraphs(*doc, a_text);
                FollowStored(a_book, before, doc->text);
                Storage::Set(a_book, std::move(*doc));
            }
        };
        const bool open = ThroughSession(a_book, [a_book, more = a_more, appendStored] {
            if (!BookSession::Get().ReplaceDocument(a_book, [&](core::RichText& a_current) { AppendParagraphs(a_current, more); })) {
                appendStored(more);  // closed in the meantime
            }
        });
        if (!open) {
            appendStored(a_more);
        }
        return true;
    }

    bool Reset(RE::FormID a_book)
    {
        if (CreatedBooks::IsCreated(a_book)) {
            // its original is empty; keep an (empty) stored text, so the menu never shows what the
            // game reads for a form that came from no plugin
            return SetText(a_book, core::RichText{});
        }
        auto original = Original(a_book);
        if (!original) {
            return false;
        }
        if (BookSession::Get().OpenBook() != a_book) {
            if (const auto before = Current(a_book)) {
                FollowStored(a_book, before->text, original->text);
            }
        }
        Storage::Erase(a_book);
        ThroughSession(a_book, [a_book, doc = std::move(*original)]() mutable {
            BookSession::Get().ReplaceDocument(a_book, [&](core::RichText& a_current) { a_current = std::move(doc); }, false);
        });
        return true;
    }

    bool SetAccess(RE::FormID a_book, core::Access a_access)
    {
        if (!IsBook(a_book)) {
            return false;
        }
        Storage::SetAccess(a_book, a_access);
        ThroughSession(a_book, [a_book] { BookSession::Get().RefreshAccess(a_book); });
        return true;
    }

    std::vector<BookmarkInfo> ListBookmarks(RE::FormID a_book)
    {
        std::vector<BookmarkInfo> list;
        for (auto& mark : Storage::FindBookmarks(a_book)) {
            const auto page = BookSession::Get().PageOfPosition(a_book, mark.position);
            list.push_back({ std::move(mark), page });
        }
        return list;
    }

    std::optional<std::size_t> AddBookmark(RE::FormID a_book, std::optional<std::size_t> a_page, std::u16string a_label, std::uint32_t a_color)
    {
        auto& session = BookSession::Get();
        const auto page = a_page ? a_page : session.CurrentPage();
        if (!page || session.OpenBook() != a_book) {
            return std::nullopt;
        }
        const auto start = session.PageStartOf(a_book, *page);
        if (!start) {
            return std::nullopt;
        }
        auto marks = Storage::FindBookmarks(a_book);
        for (std::size_t i = 0; i < marks.size(); ++i) {
            if (session.PageOfPosition(a_book, marks[i].position) == page) {
                return i;  // this page already has one
            }
        }
        const auto index = core::Insert(marks, { *start, std::move(a_label), a_color & 0xFFFFFF });
        Storage::SetBookmarks(a_book, std::move(marks));
        logger::info("Bookmark added to {:08X} on page {}", a_book, *page);
        SendBookmarksChanged(a_book);
        return index;
    }

    bool RemoveBookmark(RE::FormID a_book, std::size_t a_index)
    {
        auto marks = Storage::FindBookmarks(a_book);
        if (a_index >= marks.size()) {
            return false;
        }
        marks.erase(marks.begin() + static_cast<std::ptrdiff_t>(a_index));
        Storage::SetBookmarks(a_book, std::move(marks));
        logger::info("Bookmark {} removed from {:08X}", a_index, a_book);
        SendBookmarksChanged(a_book);
        return true;
    }

    bool GoToBookmark(std::size_t a_index)
    {
        auto&      session = BookSession::Get();
        const auto book = session.OpenBook();
        const auto marks = book ? Storage::FindBookmarks(book) : core::Bookmarks{};
        if (a_index >= marks.size()) {
            return false;
        }
        const auto page = session.PageOfPosition(book, marks[a_index].position);
        if (!page) {
            return false;
        }
        SKSE::GetTaskInterface()->AddUITask([target = *page] { BookSession::Get().GoToPage(target); });
        return true;
    }

    std::optional<std::size_t> AddBookmarkAt(RE::FormID a_book, std::size_t a_position, std::u16string a_label, std::uint32_t a_color)
    {
        if (!IsBook(a_book)) {
            return std::nullopt;
        }
        auto marks = Storage::FindBookmarks(a_book);
        for (std::size_t i = 0; i < marks.size(); ++i) {
            if (marks[i].position == a_position) {
                return i;
            }
        }
        const auto index = core::Insert(marks, { a_position, std::move(a_label), a_color & 0xFFFFFF });
        Storage::SetBookmarks(a_book, std::move(marks));
        logger::info("Bookmark added to {:08X} at the cursor ({})", a_book, a_position);
        SendBookmarksChanged(a_book);
        return index;
    }

    void ToggleBookmarkHere()
    {
        auto&      session = BookSession::Get();
        const auto book = session.OpenBook();
        if (!book) {
            return;
        }
        const auto list = ListBookmarks(book);

        if (const auto caret = session.CaretPosition()) {
            // writing: a bookmark exactly at the cursor
            for (std::size_t i = 0; i < list.size(); ++i) {
                if (list[i].mark.position == *caret) {
                    RemoveBookmark(book, i);
                    return;
                }
            }
            AddBookmarkAt(book, *caret, u"", 0);
            return;
        }

        // reading: the open spread (no cursor), marked at the top of the left page
        const auto left = session.CurrentPage();
        if (!left) {
            return;
        }
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].page && (*list[i].page == *left || *list[i].page == *left + 1)) {
                RemoveBookmark(book, i);  // on either page of the spread
                return;
            }
        }
        AddBookmark(book, left, u"", 0);
    }

    void GoToNextBookmark()
    {
        auto&      session = BookSession::Get();
        const auto book = session.OpenBook();
        const auto list = book ? ListBookmarks(book) : std::vector<BookmarkInfo>{};
        if (list.empty()) {
            if (book) {
                FailSound::Play();  // no bookmark to go to
            }
            return;
        }

        if (const auto caret = session.CaretPosition()) {
            // writing: the cursor goes to the next bookmark after it (after the last: the first)
            std::size_t next = 0;
            for (std::size_t i = 0; i < list.size(); ++i) {
                if (list[i].mark.position > *caret) {
                    next = i;
                    break;
                }
            }
            logger::info("Cursor to bookmark {} of {}", next + 1, list.size());
            session.MoveCaretTo(list[next].mark.position);
            return;
        }

        // reading: the first bookmark after this spread, else the first one
        const auto left = session.CurrentPage();
        if (!left) {
            return;
        }
        std::size_t next = 0;
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].page && *list[i].page > *left + 1) {
                next = i;
                break;
            }
        }
        logger::info("Going to bookmark {} of {}", next + 1, list.size());
        GoToBookmark(next);
    }
}
