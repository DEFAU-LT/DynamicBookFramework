#include "api/Api.h"

#include "DynamicBookFrameworkAPI.h"
#include "core/Html.h"
#include "core/Utf.h"
#include "engine/BookSession.h"
#include "engine/Books.h"
#include "engine/Events.h"
#include "engine/Storage.h"

#include <cstring>

namespace api
{
    namespace
    {
        using engine::BookSession;
        namespace Books = engine::Books;

        std::size_t CopyOut(const std::string& a_text, char* a_out, std::size_t a_size)
        {
            if (a_out && a_size > 0) {
                const std::size_t n = std::min(a_text.size(), a_size - 1);
                std::memcpy(a_out, a_text.data(), n);
                a_out[n] = '\0';
            }
            return a_text.size();
        }

        core::RichText FromHtml(const char* a_html) { return core::ImportHtml(core::ToUtf16(a_html ? a_html : "")); }

        class Framework final : public DBF_API::IFramework1
        {
        public:
            std::uint32_t Version() const override { return DBF_API::kVersion; }

            std::size_t GetText(std::uint32_t a_book, char* a_out, std::size_t a_size) const override
            {
                const auto doc = Books::Current(a_book);
                return doc ? CopyOut(core::ToUtf8(core::ExportHtml(*doc, 0, doc->Size(), core::kBookExport)), a_out, a_size) : 0;
            }

            std::size_t GetPlainText(std::uint32_t a_book, char* a_out, std::size_t a_size) const override
            {
                const auto doc = Books::Current(a_book);
                return doc ? CopyOut(core::ToUtf8(core::ToClipboardText(*doc)), a_out, a_size) : 0;
            }

            bool SetText(std::uint32_t a_book, const char* a_html) override { return Books::SetText(a_book, FromHtml(a_html)); }
            bool AppendText(std::uint32_t a_book, const char* a_html) override { return Books::Append(a_book, FromHtml(a_html)); }
            bool ResetBook(std::uint32_t a_book) override { return Books::Reset(a_book); }
            bool IsEdited(std::uint32_t a_book) const override { return engine::Storage::Find(a_book).has_value(); }

            DBF_API::Access GetAccess(std::uint32_t a_book) const override
            {
                const auto access = engine::Storage::FindAccess(a_book);
                return access ? static_cast<DBF_API::Access>(*access) : DBF_API::Access::kDefault;
            }

            bool SetAccess(std::uint32_t a_book, DBF_API::Access a_access) override
            {
                const auto value = static_cast<std::int32_t>(a_access);
                if (value < -1 || value > 2) {
                    return false;
                }
                return Books::SetAccess(a_book, static_cast<core::Access>(value));
            }

            bool CanWrite(std::uint32_t a_book) const override
            {
                const auto original = Books::Original(a_book);
                return original && Books::AccessFor(a_book, *original) != core::Access::kReadOnly;
            }

            std::uint32_t GetOpenBook() const override { return BookSession::Get().OpenBook(); }
            bool          IsWriting() const override { return BookSession::Get().IsWriting(); }

            std::int32_t GetPage() const override
            {
                const auto page = BookSession::Get().CurrentPage();
                return page ? static_cast<std::int32_t>(*page) : -1;
            }

            std::int32_t GetPageCount() const override
            {
                const auto count = BookSession::Get().PageCount();
                return count ? static_cast<std::int32_t>(*count) : -1;
            }

            bool TurnToPage(std::int32_t a_page) override
            {
                if (a_page < 0 || !BookSession::Get().IsOpen()) {
                    return false;
                }
                SKSE::GetTaskInterface()->AddUITask([a_page] { BookSession::Get().GoToPage(static_cast<std::size_t>(a_page)); });
                return true;
            }

            bool StartWriting() override
            {
                if (!BookSession::Get().IsOpen()) {
                    return false;
                }
                BookSession::Get().RequestStartWriting();
                return true;
            }

            bool StopWriting() override
            {
                if (!BookSession::Get().IsWriting()) {
                    return false;
                }
                BookSession::Get().RequestStopWriting();
                return true;
            }

            std::int32_t GetBookmarkCount(std::uint32_t a_book) const override
            {
                return static_cast<std::int32_t>(engine::Storage::FindBookmarks(a_book).size());
            }

            std::size_t GetBookmark(std::uint32_t a_book, std::int32_t a_index, char* a_label, std::size_t a_size, std::int32_t* a_page,
                std::uint32_t* a_color) const override
            {
                const auto list = Books::ListBookmarks(a_book);
                if (a_index < 0 || static_cast<std::size_t>(a_index) >= list.size()) {
                    CopyOut({}, a_label, a_size);
                    if (a_page) *a_page = -1;
                    if (a_color) *a_color = 0;
                    return 0;
                }
                const auto& info = list[static_cast<std::size_t>(a_index)];
                if (a_page) *a_page = info.page ? static_cast<std::int32_t>(*info.page) : -1;
                if (a_color) *a_color = info.mark.color;
                return CopyOut(core::ToUtf8(info.mark.label), a_label, a_size);
            }

            std::int32_t AddBookmark(std::uint32_t a_book, std::int32_t a_page, const char* a_label, std::uint32_t a_color) override
            {
                const auto page = a_page >= 0 ? std::optional(static_cast<std::size_t>(a_page)) : std::nullopt;
                const auto index = Books::AddBookmark(a_book, page, core::ToUtf16(a_label ? a_label : ""), a_color);
                return index ? static_cast<std::int32_t>(*index) : -1;
            }

            bool RemoveBookmark(std::uint32_t a_book, std::int32_t a_index) override
            {
                return a_index >= 0 && Books::RemoveBookmark(a_book, static_cast<std::size_t>(a_index));
            }

            bool GoToBookmark(std::int32_t a_index) override { return a_index >= 0 && Books::GoToBookmark(static_cast<std::size_t>(a_index)); }

            void AddListener(DBF_API::Listener a_listener, void* a_user) override { engine::Events::AddListener(a_listener, a_user); }
            void RemoveListener(DBF_API::Listener a_listener, void* a_user) override { engine::Events::RemoveListener(a_listener, a_user); }
        };

        Framework g_framework;

        // Fills in the API for a request. Returns false for versions newer than this one.
        bool Answer(DBF_API::Request& a_request, const char* a_from)
        {
            if (a_request.version == 0 || a_request.version > DBF_API::kVersion) {
                logger::warn("API: {} asked for version {}, this is version {}", a_from, a_request.version, DBF_API::kVersion);
                return false;
            }
            a_request.api = &g_framework;
            logger::info("API: handed to {}", a_from);
            return true;
        }

        void OnMessage(SKSE::MessagingInterface::Message* a_msg)
        {
            if (!a_msg || a_msg->type != DBF_API::kRequestMessage || a_msg->dataLen < sizeof(DBF_API::Request) || !a_msg->data) {
                return;
            }
            Answer(*static_cast<DBF_API::Request*>(a_msg->data), a_msg->sender ? a_msg->sender : "?");
        }
    }

    void SelfTest()
    {
        // SKSE never delivers a plugin's messages to itself, so answer the request directly; other
        // plugins reach Answer() through SKSE messaging (OnMessage).
        DBF_API::Request request;
        if (!Answer(request, "self-test") || !request.api) {
            logger::error("API self-test: no API");
            return;
        }
        logger::info("API self-test: got version {}", request.api->Version());
        request.api->AddListener(
            [](DBF_API::Event a_event, std::uint32_t a_book, void* a_api) {
                auto*             dbf = static_cast<DBF_API::IFramework1*>(a_api);
                const std::size_t length = dbf->GetText(a_book, nullptr, 0);
                logger::info("API self-test: event {} book {:08X} (text {} bytes, edited={}, can write={}, page {}/{})",
                    static_cast<int>(a_event), a_book, length, dbf->IsEdited(a_book), dbf->CanWrite(a_book), dbf->GetPage(),
                    dbf->GetPageCount());
            },
            request.api);
    }

    void Register()
    {
        // nullptr sender: requests from every plugin
        if (!SKSE::GetMessagingInterface()->RegisterListener(nullptr, OnMessage)) {
            logger::error("API: could not listen for requests from other plugins");
            return;
        }
        logger::info("API v{} ready", DBF_API::kVersion);
    }
}
