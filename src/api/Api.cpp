#include "api/Api.h"

#include "DynamicBookFrameworkAPI.h"
#include "core/Html.h"
#include "core/Utf.h"
#include "engine/BookNotes.h"
#include "engine/BookSession.h"
#include "engine/Books.h"
#include "engine/CreatedBooks.h"
#include "engine/Events.h"
#include "engine/FillSession.h"
#include "engine/Flash.h"
#include "engine/NoteOverlay.h"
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
                const int which = slot ? static_cast<int>(*slot) : -1;
                // a note on the page shows the picture: it stays until the note has left
                if (engine::NoteOverlay::CoversRightPageImage()) {
                    engine::NoteOverlay::HidePictureWhenGone(which);
                    return true;
                }
                return engine::Flash::HidePicture(movie, which);
            }

            bool HasPagePicture(std::int32_t a_side) const override
            {
                auto*      movie = engine::Flash::BookMovie();
                const auto slot = engine::BookSession::Get().SlotForSide(a_side);
                return movie && slot && engine::Flash::HasPicture(movie, *slot);
            }

            bool ShowPageNote(const char* a_model, [[maybe_unused]] const char* a_texture) override
            {
                return a_model && *a_model && engine::NoteOverlay::Show(a_model);  // a_texture: unused (the note shows the right page)
            }

            bool HidePageNote() override { return engine::NoteOverlay::Hide(); }

            bool HasPageNote() const override { return engine::NoteOverlay::IsShown(); }

            bool SetBookCodex(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height,
                const DBF_API::PageMark* a_marks, std::int32_t a_count, const char* a_font, std::uint32_t a_color, bool a_relevant) override
            {
                if (!a_id || !*a_id || !a_model || !*a_model || !a_image || !*a_image || a_width <= 0 || a_height <= 0) {
                    return false;
                }
                engine::BookNotes::Codex codex;
                codex.model = a_model;
                codex.image = PictureImage(a_image);
                codex.width = a_width;
                codex.height = a_height;
                codex.marks = PictureMarks(a_marks, a_count);
                codex.font = a_font && *a_font ? a_font : "$HandwrittenFont";
                codex.color = a_color & 0xFFFFFF;
                return engine::BookNotes::SetCodex(a_id, std::move(codex), a_relevant);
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
                if (!a_id || !*a_id || !a_model || !*a_model || !a_image || !*a_image || a_width <= 0 || a_height <= 0) {
                    return false;
                }
                engine::BookNotes::Codex codex;
                codex.model = a_model;
                codex.image = PictureImage(a_image);
                codex.width = a_width;
                codex.height = a_height;
                codex.marks = PictureMarks2(a_marks, a_count, a_fontCount);
                codex.font = PictureFonts(a_fonts, a_fontCount);  // book.swf splits "a|b" and picks each mark's
                codex.color = a_color & 0xFFFFFF;
                return engine::BookNotes::SetCodex(a_id, std::move(codex), a_relevant);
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
                engine::BookNotes::Codex codex;
                codex.model = a_model;
                codex.image = PictureWithLayers(a_image, a_layers, a_layerCount);
                codex.width = a_width;
                codex.height = a_height;
                codex.marks = PictureMarks2(a_marks, a_count, a_fontCount);
                codex.font = PictureFonts(a_fonts, a_fontCount);
                codex.color = a_color & 0xFFFFFF;
                return engine::BookNotes::SetCodex(a_id, std::move(codex), a_relevant);
            }

            bool RemoveBookCodex(const char* a_id) override
            {
                engine::BookNotes::RemoveCodex(a_id ? a_id : "");
                return true;
            }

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

    namespace
    {
        // bDebug test puzzle, playable on a book titled "Puzzle Test" (SKSE Menu Framework > Create a
        // book): what the Transcription Framework will do, through the public API only.
        constexpr std::string_view kTestAnswer = "LET PROTECTIVE BARRIER NOW RESTORE";

        std::string TestPage(bool a_solved)
        {
            // blanks need a little letter spacing (or they run together into one line) and wider
            // gaps between words, so every letter and word can be counted
            std::string blanks;
            for (const char c : kTestAnswer) {
                blanks += c == ' ' ? std::string("  ") : std::string(1, a_solved ? c : '_');
            }
            return std::format(
                "<p align='center'><font face='$MageScriptFont' size='22'>{}</font></p><p> </p>"
                "<p align='center'><font face='$HandwrittenFont' size='22' letterspacing='4'>{}</font></p>",
                kTestAnswer, blanks);
        }

        // the letter each blank stands for (blanks are numbered in reading order, spaces skipped)
        std::string TestLetters()
        {
            std::string letters;
            for (const char c : kTestAnswer) {
                if (c != ' ') {
                    letters += c;
                }
            }
            return letters;
        }

        void TestPuzzle(DBF_API::IFramework1* a_dbf, DBF_API::Event a_event, std::uint32_t a_book)
        {
            const auto* book = RE::TESForm::LookupByID<RE::TESObjectBOOK>(a_book);
            if (!book || std::string_view(book->GetName() ? book->GetName() : "") != "Puzzle Test") {
                return;
            }
            const std::string letters = TestLetters();
            switch (a_event) {
            case DBF_API::Event::kBookOpened:
                if (a_dbf->GetPlainText(a_book, nullptr, 0) > 2) {
                    logger::info("Test puzzle: already solved, the transcription is shown");
                    break;
                }
                a_dbf->BeginFill(a_book, TestPage(false).c_str(), "$HandwrittenFont");
                a_dbf->RevealFill(0, 'L');  // as if L were mastered
                logger::info("Test puzzle started ({} blanks)", a_dbf->GetFillSlotCount());
                break;
            case DBF_API::Event::kFillEnter:
                {
                    std::int32_t  slots[128];
                    std::uint32_t typed[128];
                    const auto    count = std::min(a_dbf->GetFillTyped(slots, typed, 128), 128);
                    bool          right[128];
                    for (std::int32_t i = 0; i < count; ++i) {
                        right[i] = slots[i] < static_cast<std::int32_t>(letters.size()) && static_cast<std::uint32_t>(letters[slots[i]]) == typed[i];
                    }
                    a_dbf->JudgeFill(right, count);
                    if (count == 1) {  // a probe: show where that letter is
                        std::vector<std::int32_t>  hintSlots;
                        std::vector<std::uint32_t> hintLetters;
                        for (std::size_t i = 0; i < letters.size(); ++i) {
                            if (static_cast<std::uint32_t>(letters[i]) == typed[0]) {
                                hintSlots.push_back(static_cast<std::int32_t>(i));
                                hintLetters.push_back(typed[0]);
                            }
                        }
                        a_dbf->ShowFillHints(hintSlots.data(), hintLetters.data(), static_cast<std::int32_t>(hintSlots.size()));
                    }
                    logger::info("Test puzzle: Enter with {} letters (one Enter = one attempt)", count);
                    break;
                }
            case DBF_API::Event::kFillDone:
                a_dbf->FinishFill(TestPage(true).c_str());
                logger::info("Test puzzle solved: the transcription stays in the book");
                break;
            default:
                break;
            }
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
                auto* dbf = static_cast<DBF_API::IFramework1*>(a_api);
                if (a_event != DBF_API::Event::kFillEnter) {
                    logger::info("API self-test: event {} book {:08X} (text {} bytes, edited={}, can write={}, page {}/{})",
                        static_cast<int>(a_event), a_book, dbf->GetText(a_book, nullptr, 0), dbf->IsEdited(a_book), dbf->CanWrite(a_book),
                        dbf->GetPage(), dbf->GetPageCount());
                }
                TestPuzzle(dbf, a_event, a_book);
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
