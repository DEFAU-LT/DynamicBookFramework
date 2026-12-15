#include "engine/FillSession.h"

#include "core/Html.h"
#include "engine/BookSession.h"
#include "engine/Events.h"

namespace engine::FillSession
{
    namespace
    {
        std::atomic<bool> g_active{ false };
        RE::FormID        g_book{ 0 };
        core::RichText    g_base;  // the page as given, blanks as '_'
        core::FillIn      g_fill;
        std::u16string    g_letterFont;
        bool              g_textInput{ false };

        constexpr std::uint32_t kCursorColor = 0x8B1A1A;  // the blank being written: dark red ink
        constexpr std::uint32_t kHintColor = 0x9C8F80;    // hints: faded ink

        void TextInput(bool a_on)
        {
            if (g_textInput != a_on) {
                if (auto* controls = RE::ControlMap::GetSingleton()) {
                    controls->AllowTextInput(a_on);  // CharEvents for the typed letters
                    g_textInput = a_on;
                }
            }
        }

        char16_t Upper(std::uint32_t a_c)
        {
            if (a_c >= u'a' && a_c <= u'z') {
                return static_cast<char16_t>(a_c - 0x20);
            }
            if (a_c >= 0xE0 && a_c <= 0xFE && a_c != 0xF7) {
                return static_cast<char16_t>(a_c - 0x20);  // Latin-1 letters (é -> É)
            }
            return static_cast<char16_t>(a_c);
        }

        void Render()
        {
            if (!g_active) {
                return;
            }
            core::RichText doc = g_base;
            // the blanks' own style (size, colour of the page), with the letter font
            core::CharStyle solved = g_fill.Empty() || g_fill.Slots()[0].position >= doc.Size() ? core::CharStyle{} : doc.StyleAt(g_fill.Slots()[0].position);
            if (!g_letterFont.empty()) {
                solved.face = g_letterFont;
            }
            core::CharStyle cursor = solved;
            cursor.color = kCursorColor;
            core::CharStyle hint = solved;
            hint.color = kHintColor;
            g_fill.Render(doc, solved, cursor, hint, true);
            BookSession::Get().ShowDocument(g_book, std::move(doc));
        }

        // A puzzle that fits on one page is shown in its middle: half of the free lines go above it.
        void CentreVertically(core::RichText& a_doc)
        {
            auto& session = BookSession::Get();
            if (a_doc.Empty() || !session.FitsOnePage(a_doc)) {
                return;
            }
            const auto withLines = [&](std::size_t a_lines) {
                core::RichText lines;
                for (std::size_t i = 0; i < a_lines; ++i) {
                    lines.AppendTerminator(core::kParagraph, core::Align::kCenter);
                }
                lines.tailAlign = a_doc.ParagraphAlignAt(0);  // the puzzle's first paragraph keeps its alignment
                core::RichText doc = a_doc;
                doc.Replace(0, 0, lines);
                return doc;
            };
            std::size_t lo = 0, hi = 80;  // the most empty lines that still fit
            while (lo < hi) {
                const std::size_t probe = (lo + hi + 1) / 2;
                if (session.FitsOnePage(withLines(probe))) {
                    lo = probe;
                } else {
                    hi = probe - 1;
                }
            }
            a_doc = withLines(lo / 2);
        }

        void Clear()
        {
            g_active = false;
            g_book = 0;
            g_base = {};
            g_fill = {};
            TextInput(false);
        }
    }

    bool IsActive() { return g_active.load(); }
    RE::FormID Book() { return g_active ? g_book : 0; }

    bool Begin(RE::FormID a_book, std::u16string_view a_html, std::u16string_view a_letterFont)
    {
        auto& session = BookSession::Get();
        if (a_book == 0 || session.OpenBook() != a_book) {
            logger::warn("Fill-in: book {:08X} is not open", a_book);
            return false;
        }
        session.StopWriting();
        g_base = core::ImportHtml(a_html);
        CentreVertically(g_base);
        g_fill = core::FillIn::FromBlanks(g_base.text, 0, g_base.Size());
        if (g_fill.Empty()) {
            logger::warn("Fill-in: the page for {:08X} has no blanks", a_book);
            Clear();
            return false;
        }
        g_book = a_book;
        g_letterFont = a_letterFont;
        g_active = true;
        TextInput(true);
        Render();
        logger::info("Fill-in started on {:08X}: {} blanks", a_book, g_fill.Slots().size());
        return true;
    }

    bool Finish(std::optional<std::u16string_view> a_keep)
    {
        if (!g_active) {
            return false;
        }
        const auto book = g_book;
        Clear();
        auto& session = BookSession::Get();
        if (a_keep) {
            auto kept = core::ImportHtml(*a_keep);
            CentreVertically(kept);  // stays where the puzzle was
            session.KeepDocument(book, std::move(kept));
        } else {
            session.ShowOwnDocument(book);
        }
        logger::info("Fill-in finished on {:08X}{}", book, a_keep ? " (page kept)" : "");
        return true;
    }

    std::size_t SlotCount() { return g_active ? g_fill.Slots().size() : 0; }
    bool        Complete() { return g_active && g_fill.Complete(); }
    std::vector<core::FillGuess> Typed() { return g_active ? g_fill.Typed() : std::vector<core::FillGuess>{}; }

    bool Reveal(std::size_t a_slot, char16_t a_letter)
    {
        if (!g_active || a_slot >= g_fill.Slots().size()) {
            return false;
        }
        g_fill.Reveal(a_slot, a_letter);
        Render();
        return true;
    }

    bool Judge(const std::vector<bool>& a_right)
    {
        if (!g_active) {
            return false;
        }
        g_fill.Judge(a_right);
        Render();
        return true;
    }

    bool ShowHints(std::vector<core::FillGuess> a_hints)
    {
        if (!g_active) {
            return false;
        }
        g_fill.ShowHints(std::move(a_hints));
        Render();
        return true;
    }

    bool KeepHints(const std::vector<core::FillGuess>& a_hints)
    {
        if (!g_active) {
            return false;
        }
        g_fill.KeepHints(a_hints);
        Render();
        return true;
    }

    void Type(std::uint32_t a_char)
    {
        if (g_active && a_char > 0x20 && a_char != 0x7F && a_char < 0x10000 && g_fill.Type(Upper(a_char))) {
            Render();
        }
    }

    void Backspace()
    {
        if (g_active) {
            g_fill.Backspace();
            Render();
        }
    }

    void Delete()
    {
        if (g_active) {
            g_fill.Delete();
            Render();
        }
    }

    void Move(int a_direction)
    {
        if (g_active) {
            g_fill.Move(a_direction);
            Render();
        }
    }

    void ClickAt(std::size_t a_position)
    {
        if (!g_active) {
            return;
        }
        const auto& slots = g_fill.Slots();
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (slots[i].position == a_position) {
                g_fill.SetCursor(i);
                Render();
                return;
            }
        }
    }

    void Home()
    {
        if (g_active) {
            g_fill.Home();
            Render();
        }
    }

    void End()
    {
        if (g_active) {
            g_fill.End();
            Render();
        }
    }

    void Enter()
    {
        if (!g_active) {
            return;
        }
        const auto book = g_book;
        if (g_fill.Complete()) {
            Events::Send(DBF_API::Event::kFillDone, book);  // the owner finishes (and calls Finish)
        } else if (!g_fill.Typed().empty()) {
            Events::Send(DBF_API::Event::kFillEnter, book);  // the owner judges, may show hints
        }
    }

    void OnMenuClose()
    {
        if (g_active) {
            logger::info("Fill-in on {:08X} closed with the book", g_book);
        }
        Clear();
    }

    void OnDocumentReplaced()
    {
        Clear();
    }
}
