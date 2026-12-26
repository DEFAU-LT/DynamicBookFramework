#include "api/Api.h"

#include "Settings.h"

#include "DynamicBookFrameworkAPI.h"
#include "core/Html.h"
#include "core/Utf.h"
#include "engine/BookSession.h"
#include "engine/Addons.h"
#include "engine/BookScene.h"
#include "engine/Books.h"
#include "engine/CreatedBooks.h"
#include "engine/Events.h"
#include "engine/FillSession.h"
#include "engine/Flash.h"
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

        // The image loader files an image under a hash (CRC32) of its path as the game rewrites it in a
        // book's text: lower case, '/' turned into '\\'. A page must ask with the same.
        std::string PictureImage(const char* a_image)
        {
            std::string image = a_image;
            if (!image.starts_with("img://")) {
                image = "img://" + image;
            }
            std::ranges::transform(image, image.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
            std::replace(image.begin() + 6, image.end(), '/', '\\');  // after "img://"
            return image;
        }

        // book.swf: fonts "a|b|c"; marks "x,y,w,h,letter,font,colour;" (font index, decimal colour, -1: the picture's)
        std::string PictureFonts(const char* const* a_fonts, std::int32_t a_fontCount)
        {
            std::string fonts;
            for (std::int32_t i = 0; a_fonts && i < a_fontCount; ++i) {
                fonts += std::string(i ? "|" : "") + (a_fonts[i] && *a_fonts[i] ? a_fonts[i] : "$HandwrittenFont");
            }
            return fonts.empty() ? std::string("$HandwrittenFont") : fonts;
        }

        std::string PictureMarks2(const DBF_API::PageMark2* a_marks, std::int32_t a_count, std::int32_t a_fontCount)
        {
            std::string marks;
            for (std::int32_t i = 0; a_marks && i < a_count; ++i) {
                const auto& m = a_marks[i];
                if (m.letter == 0 || m.letter >= 0x10000) {
                    continue;
                }
                const long long colour = m.color == 0xFFFFFFFF ? -1 : static_cast<long long>(m.color & 0xFFFFFF);
                marks += std::format("{},{},{},{},{},{},{};", m.x, m.y, m.width, m.height, m.letter, std::clamp(m.font, 0, std::max(0, a_fontCount - 1)), colour);
            }
            return marks;
        }

        // the picture's image with its layers, as book.swf takes them: "base|layer@x,y,w,h|..."
        std::string PictureWithLayers(const char* a_image, const DBF_API::PictureLayer* a_layers, std::int32_t a_count)
        {
            std::string out = PictureImage(a_image);
            for (std::int32_t i = 0; a_layers && i < a_count; ++i) {
                const auto& l = a_layers[i];
                if (l.image && *l.image && l.width > 0 && l.height > 0) {
                    out += std::format("|{}@{},{},{},{}", PictureImage(l.image), l.x, l.y, l.width, l.height);
                }
            }
            return out;
        }

        std::string PictureMarks(const DBF_API::PageMark* a_marks, std::int32_t a_count)
        {
            std::string marks;
            for (std::int32_t i = 0; a_marks && i < a_count; ++i) {
                const auto& m = a_marks[i];
                if (m.letter == 0 || m.letter >= 0x10000) {
                    continue;
                }
                marks += std::format("{},{},{},{},{};", m.x, m.y, m.width, m.height, m.letter);
            }
            return marks;
        }

        // A plugin's add-on (API v8) as one of the book menu's add-ons: types turned into the public ones.
        class PublicAddon final : public engine::Addons::IBookAddon
        {
        public:
            explicit PublicAddon(DBF_API::IBookAddon* a_addon) :
                _addon(a_addon)
            {}

            [[nodiscard]] DBF_API::IBookAddon* Wrapped() const { return _addon; }

            void OnBookClosing() override { _addon->OnBookClosing(); }
            void OnBookClosed() override { _addon->OnBookClosed(); }
            void OnMenuGone() override { _addon->OnMenuGone(); }
            void OnClosingSwing() override { _addon->OnClosingSwing(); }
            void OnPageTurn() override { _addon->OnPageTurn(); }
            void OnFrame(float a_seconds) override { _addon->OnFrame(a_seconds); }
            void OnNoteRead(RE::NiAVObject* a_note) override { _addon->OnNoteRead(a_note); }
            bool OnMouse(bool a_right, bool a_shift) override { return _addon->OnMouse(a_right, a_shift); }
            bool TakesClick() override { return _addon->TakesClick(); }
            bool TakesKey(RE::InputEvent* a_event) override { return _addon->TakesKey(a_event); }
            std::optional<std::u16string> SlotText(std::size_t a_slot) override
            {
                const char16_t* html = _addon->SlotHtml(static_cast<std::int32_t>(a_slot));
                return html ? std::optional(std::u16string(html)) : std::nullopt;
            }
            bool CoversPage(int a_page, int a_image, int a_renderTargets) override { return _addon->CoversPage(a_page, a_image, a_renderTargets); }
            bool WantsWriting() override { return _addon->WantsWriting(); }
            bool StartWriting() override { return _addon->StartWriting(); }
            void StopWriting() override { _addon->StopWriting(); }
            void OnOverflow() override { _addon->OnOverflow(); }
            void RestoreDraft(const core::RichText& a_doc, std::size_t a_caret) override
            {
                _addon->RestoreDraft(core::ToUtf8(core::ExportHtml(a_doc, 0, a_doc.Size(), core::kBookExport)).c_str(), a_caret);
            }
            bool IsWriting() override { return _addon->IsWriting(); }
            bool SetCodex(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height,
                const DBF_API::PictureLayer* a_layers, std::int32_t a_layerCount, const DBF_API::PageMark2* a_marks, std::int32_t a_count,
                const char* const* a_fonts, std::int32_t a_fontCount, std::uint32_t a_color, bool a_relevant) override
            {
                return _addon->SetCodex(a_id, a_model, a_image, a_width, a_height, a_layers, a_layerCount, a_marks, a_count, a_fonts,
                    a_fontCount, a_color, a_relevant);
            }
            void RemoveCodex(const char* a_id) override { _addon->RemoveCodex(a_id); }

        private:
            DBF_API::IBookAddon* _addon;
        };

        std::mutex                               g_addonLock;
        std::vector<std::unique_ptr<PublicAddon>> g_publicAddons;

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

            bool SetText(std::uint32_t a_book, const char* a_html) override
            {
                return Books::SetText(a_book, core::ImportBook(core::ToUtf16(a_html ? a_html : "")));
            }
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

            std::uint32_t CreateBook(std::uint32_t a_template, const char* a_title) override
            {
                return Books::CreateBook(a_template, a_title ? a_title : "");
            }

            bool SetBookTitle(std::uint32_t a_book, const char* a_title) override
            {
                return engine::CreatedBooks::SetTitle(a_book, a_title ? a_title : "");
            }

            bool IsCreatedBook(std::uint32_t a_book) const override { return engine::CreatedBooks::IsCreated(a_book); }

            bool BeginFill(std::uint32_t a_book, const char* a_html, const char* a_letterFont) override
            {
                return engine::FillSession::Begin(a_book, core::ToUtf16(a_html ? a_html : ""), core::ToUtf16(a_letterFont ? a_letterFont : ""));
            }

            std::int32_t GetFillSlotCount() const override
            {
                return engine::FillSession::IsActive() ? static_cast<std::int32_t>(engine::FillSession::SlotCount()) : -1;
            }

            bool RevealFill(std::int32_t a_slot, std::uint32_t a_letter) override
            {
                return a_slot >= 0 && a_letter < 0x10000 && engine::FillSession::Reveal(static_cast<std::size_t>(a_slot), static_cast<char16_t>(a_letter));
            }

            std::int32_t GetFillTyped(std::int32_t* a_slots, std::uint32_t* a_letters, std::int32_t a_max) const override
            {
                const auto typed = engine::FillSession::Typed();
                for (std::int32_t i = 0; i < a_max && i < static_cast<std::int32_t>(typed.size()); ++i) {
                    if (a_slots) a_slots[i] = static_cast<std::int32_t>(typed[i].slot);
                    if (a_letters) a_letters[i] = typed[i].letter;
                }
                return static_cast<std::int32_t>(typed.size());
            }

            bool JudgeFill(const bool* a_right, std::int32_t a_count) override
            {
                std::vector<bool> right;
                for (std::int32_t i = 0; a_right && i < a_count; ++i) {
                    right.push_back(a_right[i]);
                }
                return engine::FillSession::Judge(right);
            }

            bool ShowFillHints(const std::int32_t* a_slots, const std::uint32_t* a_letters, std::int32_t a_count) override
            {
                std::vector<core::FillGuess> hints;
                for (std::int32_t i = 0; a_slots && a_letters && i < a_count; ++i) {
                    if (a_slots[i] >= 0 && a_letters[i] < 0x10000) {
                        hints.push_back({ static_cast<std::size_t>(a_slots[i]), static_cast<char16_t>(a_letters[i]) });
                    }
                }
                return engine::FillSession::ShowHints(std::move(hints));
            }

            bool KeepFillHints(const std::int32_t* a_slots, const std::uint32_t* a_letters, std::int32_t a_count) override
            {
                std::vector<core::FillGuess> hints;
                for (std::int32_t i = 0; a_slots && a_letters && i < a_count; ++i) {
                    if (a_slots[i] >= 0 && a_letters[i] < 0x10000) {
                        hints.push_back({ static_cast<std::size_t>(a_slots[i]), static_cast<char16_t>(a_letters[i]) });
                    }
                }
                return engine::FillSession::KeepHints(hints);
            }

            bool IsFillComplete() const override { return engine::FillSession::Complete(); }

            bool FinishFill(const char* a_keepHtml) override
            {
                if (!a_keepHtml) {
                    return engine::FillSession::Finish(std::nullopt);
                }
                const auto keep = core::ToUtf16(a_keepHtml);
                return engine::FillSession::Finish(std::u16string_view(keep));
            }

            bool ShowPagePicture(std::int32_t a_side, const char* a_image, float a_width, float a_height, const DBF_API::PageMark* a_marks,
                std::int32_t a_count, const char* a_font, std::uint32_t a_color, bool a_backdrop) override
            {
                auto*      movie = engine::Flash::BookMovie();
                const auto slot = engine::BookSession::Get().SlotForSide(a_side);
                if (!movie || !slot || !a_image || !*a_image || a_width <= 0 || a_height <= 0) {
                    return false;
                }
                return engine::Flash::ShowPicture(movie, *slot, PictureImage(a_image), a_width, a_height, PictureMarks(a_marks, a_count), a_font && *a_font ? a_font : "$HandwrittenFont",
                    a_color & 0xFFFFFF, a_backdrop);
            }

            bool HidePagePicture(std::int32_t a_side) override
            {
                auto* movie = engine::Flash::BookMovie();
                if (!movie) {
                    return false;
                }
                const auto slot = a_side < 0 ? std::optional<std::size_t>{} : engine::BookSession::Get().SlotForSide(a_side);
                if (a_side >= 0 && !slot) {
                    return false;
                }
                return engine::Flash::HidePicture(movie, slot ? static_cast<int>(*slot) : -1);
            }

            bool HasPagePicture(std::int32_t a_side) const override
            {
                auto*      movie = engine::Flash::BookMovie();
                const auto slot = engine::BookSession::Get().SlotForSide(a_side);
                return movie && slot && engine::Flash::HasPicture(movie, *slot);
            }

            // v3's note laid on the right page moved to Side Notes with the notes (its codex browsing replaces it)
            bool ShowPageNote([[maybe_unused]] const char* a_model, [[maybe_unused]] const char* a_texture) override
            {
                static std::once_flag once;
                std::call_once(once, [] { logger::info("API: ShowPageNote is retired (Side Notes lays notes on books)"); });
                return false;
            }

            bool HidePageNote() override { return false; }

            bool HasPageNote() const override { return false; }

            // codices go to the add-on that browses them (Side Notes); v4's marks are v5's with one font
            bool SetBookCodex(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height,
                const DBF_API::PageMark* a_marks, std::int32_t a_count, const char* a_font, std::uint32_t a_color, bool a_relevant) override
            {
                std::vector<DBF_API::PageMark2> marks;
                for (std::int32_t i = 0; a_marks && i < a_count; ++i) {
                    marks.push_back({ a_marks[i].x, a_marks[i].y, a_marks[i].width, a_marks[i].height, a_marks[i].letter, 0, 0xFFFFFFFF });
                }
                const char* fonts[] = { a_font && *a_font ? a_font : "$HandwrittenFont" };
                return SetBookCodex3(a_id, a_model, a_image, a_width, a_height, nullptr, 0, marks.data(), static_cast<std::int32_t>(marks.size()),
                    fonts, 1, a_color, a_relevant);
            }

            bool ShowPagePicture2(std::int32_t a_side, const char* a_image, float a_width, float a_height, const DBF_API::PageMark2* a_marks,
                std::int32_t a_count, const char* const* a_fonts, std::int32_t a_fontCount, std::uint32_t a_color, bool a_backdrop) override
            {
                auto*      movie = engine::Flash::BookMovie();
                const auto slot = engine::BookSession::Get().SlotForSide(a_side);
                if (!movie || !slot || !a_image || !*a_image || a_width <= 0 || a_height <= 0) {
                    return false;
                }
                return engine::Flash::ShowPicture(movie, *slot, PictureImage(a_image), a_width, a_height, PictureMarks2(a_marks, a_count, a_fontCount),
                    PictureFonts(a_fonts, a_fontCount), a_color & 0xFFFFFF, a_backdrop);
            }

            bool SetBookCodex2(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height, const DBF_API::PageMark2* a_marks,
                std::int32_t a_count, const char* const* a_fonts, std::int32_t a_fontCount, std::uint32_t a_color, bool a_relevant) override
            {
                return SetBookCodex3(a_id, a_model, a_image, a_width, a_height, nullptr, 0, a_marks, a_count, a_fonts, a_fontCount, a_color, a_relevant);
            }

            bool ShowPagePicture3(std::int32_t a_side, const char* a_image, float a_width, float a_height, const DBF_API::PictureLayer* a_layers,
                std::int32_t a_layerCount, const DBF_API::PageMark2* a_marks, std::int32_t a_count, const char* const* a_fonts, std::int32_t a_fontCount,
                std::uint32_t a_color, bool a_backdrop) override
            {
                auto*      movie = engine::Flash::BookMovie();
                const auto slot = engine::BookSession::Get().SlotForSide(a_side);
                if (!movie || !slot || !a_image || !*a_image || a_width <= 0 || a_height <= 0) {
                    return false;
                }
                return engine::Flash::ShowPicture(movie, *slot, PictureWithLayers(a_image, a_layers, a_layerCount), a_width, a_height,
                    PictureMarks2(a_marks, a_count, a_fontCount), PictureFonts(a_fonts, a_fontCount), a_color & 0xFFFFFF, a_backdrop);
            }

            bool SetBookCodex3(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height,
                const DBF_API::PictureLayer* a_layers, std::int32_t a_layerCount, const DBF_API::PageMark2* a_marks, std::int32_t a_count,
                const char* const* a_fonts, std::int32_t a_fontCount, std::uint32_t a_color, bool a_relevant) override
            {
                if (!a_id || !*a_id || !a_model || !*a_model || !a_image || !*a_image || a_width <= 0 || a_height <= 0) {
                    return false;
                }
                return engine::Addons::SetCodex(a_id, a_model, a_image, a_width, a_height, a_layers, a_layerCount, a_marks, a_count, a_fonts, a_fontCount,
                    a_color & 0xFFFFFF, a_relevant);
            }

            bool RemoveBookCodex(const char* a_id) override
            {
                engine::Addons::RemoveCodex(a_id);
                return true;
            }

            void AddListener(DBF_API::Listener a_listener, void* a_user) override { engine::Events::AddListener(a_listener, a_user); }
            void RemoveListener(DBF_API::Listener a_listener, void* a_user) override { engine::Events::RemoveListener(a_listener, a_user); }

            // --- version 8: book menu add-ons ----------------------------------------------------------
            bool RegisterAddon(DBF_API::IBookAddon* a_addon) override
            {
                if (!a_addon) {
                    return false;
                }
                std::scoped_lock lock(g_addonLock);
                for (const auto& known : g_publicAddons) {
                    if (known->Wrapped() == a_addon) {
                        return true;
                    }
                }
                g_publicAddons.push_back(std::make_unique<PublicAddon>(a_addon));
                engine::Addons::Register(g_publicAddons.back().get());
                logger::info("API: a book menu add-on registered");
                return true;
            }

            bool IsNoteOpen() const override { return engine::BookSession::Get().IsNoteOpen(); }

            std::uint32_t GetEditKey() const override { return Settings::Get().editKey; }

            std::int32_t SlotForSide(std::int32_t a_side) const override
            {
                const auto slot = engine::BookSession::Get().SlotForSide(a_side);
                return slot ? static_cast<std::int32_t>(*slot) : -1;
            }

            void RefreshSlots() override
            {
                if (auto* movie = engine::Flash::BookMovie()) {
                    engine::Flash::RefreshSlots(movie);
                }
            }

            bool ShowSlotPicture(std::int32_t a_slot, const char* a_image, float a_width, float a_height, const DBF_API::PictureLayer* a_layers,
                std::int32_t a_layerCount, const DBF_API::PageMark2* a_marks, std::int32_t a_count, const char* const* a_fonts,
                std::int32_t a_fontCount, std::uint32_t a_color, bool a_backdrop) override
            {
                auto* movie = engine::Flash::BookMovie();
                if (!movie || a_slot < 0 || !a_image || !*a_image) {
                    return false;
                }
                return engine::Flash::ShowPicture(movie, static_cast<std::size_t>(a_slot), PictureWithLayers(a_image, a_layers, a_layerCount), a_width,
                    a_height, PictureMarks2(a_marks, a_count, a_fontCount), PictureFonts(a_fonts, a_fontCount), a_color, a_backdrop);
            }

            void HideSlotPicture(std::int32_t a_slot) override
            {
                if (auto* movie = engine::Flash::BookMovie()) {
                    engine::Flash::HidePicture(movie, a_slot);
                }
            }

            bool BeginSlotEdit(std::int32_t a_slot, std::size_t a_caret, std::size_t a_length) override
            {
                auto* movie = engine::Flash::BookMovie();
                return movie && a_slot >= 0 && engine::Flash::BeginEdit(movie, static_cast<std::size_t>(a_slot), a_caret, a_length);
            }

            std::size_t EndSlotEdit(char* a_html, std::size_t a_size, std::size_t* a_caret) override
            {
                auto*      movie = engine::Flash::BookMovie();
                const auto page = movie ? engine::Flash::EndEdit(movie) : std::nullopt;
                if (!page) {
                    return 0;
                }
                if (a_caret) {
                    *a_caret = page->caret;
                }
                return CopyOut(core::ToUtf8(page->html), a_html, a_size);
            }

            void SetEditFocus(bool a_focus) override
            {
                if (auto* movie = engine::Flash::BookMovie()) {
                    engine::Flash::SetFocus(movie, a_focus);
                }
            }

            std::size_t FitOnPage(const char* a_html) override
            {
                auto* movie = engine::Flash::BookMovie();
                if (!movie) {
                    return 0;
                }
                const auto doc = FromHtml(a_html);
                return engine::Flash::MakeMeasurer(movie, engine::BookSession::Get().PageExportOptions())(doc, 0, doc.Size());
            }

            std::size_t TakeLegacyNotePins(std::uint32_t* a_pairs, std::size_t a_maxPairs) override
            {
                if (!a_pairs) {
                    return engine::Storage::LegacyNotePinCount();  // asking how many: nothing taken
                }
                const auto pins = engine::Storage::TakeLegacyNotePins();
                for (std::size_t i = 0; a_pairs && i < pins.size() && i < a_maxPairs; ++i) {
                    a_pairs[2 * i] = pins[i].first;
                    a_pairs[2 * i + 1] = pins[i].second;
                }
                return pins.size();
            }

            void SetOverlayHitTest(DBF_API::OverlayHitTest a_test, void* a_user) override { engine::Addons::SetOverlayHitTest(a_test, a_user); }

            void SetKeyCapture(bool a_capture) override { engine::Addons::SetKeyCapture(a_capture); }

            bool ApplyFormat(const char* a_kind, const char* a_value) override
            {
                if (!a_kind) {
                    return false;
                }
                return engine::BookSession::Get().ApplyFormat(a_kind, a_value ? a_value : "");
            }

            bool InsertHtml(const char* a_html) override
            {
                if (!a_html || !*a_html) {
                    return false;
                }
                return engine::BookSession::Get().InsertAtCaret(core::ImportHtml(core::ToUtf16(a_html), false));  // keeps a lone [pagebreak]
            }

            bool Undo() override
            {
                auto& session = engine::BookSession::Get();
                if (!session.IsWriting()) {
                    return false;
                }
                session.Undo();
                return true;
            }

            bool Redo() override
            {
                auto& session = engine::BookSession::Get();
                if (!session.IsWriting()) {
                    return false;
                }
                session.Redo();
                return true;
            }

            void SetWheelCapture(bool a_capture) override { engine::Addons::SetWheelCapture(a_capture); }

            std::int32_t PageForSlot(std::int32_t a_slot) const override
            {
                if (a_slot < 0 || a_slot > 3) {
                    return -1;
                }
                const auto page = engine::BookSession::Get().PageForSlot(static_cast<std::size_t>(a_slot));
                return page ? static_cast<std::int32_t>(*page) : -1;
            }

            bool PickPage(float a_x, float a_y, DBF_API::PagePoint* a_out) override
            {
                if (!a_out) {
                    return false;
                }
                if (a_x < 0.0f) {
                    const auto cursor = engine::BookScene::Cursor();
                    if (!cursor) {
                        return false;
                    }
                    std::tie(a_x, a_y) = *cursor;
                }
                const auto hit = engine::BookScene::Pick(a_x, a_y);
                if (!hit) {
                    return false;
                }
                a_out->side = IsNoteOpen() ? 0 : hit->side;
                a_out->slot = SlotForSide(a_out->side);
                a_out->u = hit->u;
                a_out->v = hit->v;
                a_out->fx = hit->fx;
                a_out->fy = hit->fy;
                a_out->inText = hit->inText;
                return a_out->slot >= 0;
            }

            std::size_t PageHtml(const char* a_html, char16_t* a_out, std::size_t a_size) override
            {
                const auto doc = FromHtml(a_html);
                const auto html = core::ExportHtml(doc, 0, doc.Size(), engine::BookSession::Get().PageExportOptions());
                if (a_out && a_size > 0) {
                    const auto n = (std::min)(html.size(), a_size - 1);
                    std::copy_n(html.data(), n, a_out);
                    a_out[n] = u'\0';
                }
                return html.size() + 1;
            }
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
