#include "Test.h"

#include "core/BookModel.h"
#include "core/History.h"
#include "core/Html.h"

using namespace core;

namespace
{
    HistoryEntry State(std::u16string_view a_text, std::size_t a_caret) { return { RichText::Plain(a_text), a_caret }; }
}

TEST(History_UndoRedo)
{
    History h;
    h.Push(State(u"", 0));
    h.Push(State(u"Hello", 5));
    // now: "Hello world"
    auto u1 = h.Undo(State(u"Hello world", 11));
    CHECK(u1.has_value());
    CHECK_EQ(u1->doc.text, std::u16string(u"Hello"));
    auto u2 = h.Undo(*u1);
    CHECK_EQ(u2->doc.text, std::u16string(u""));
    CHECK(!h.Undo(*u2));
    auto r1 = h.Redo(*u2);
    CHECK_EQ(r1->doc.text, std::u16string(u"Hello"));
    auto r2 = h.Redo(*r1);
    CHECK_EQ(r2->doc.text, std::u16string(u"Hello world"));
    CHECK_EQ(r2->caret, std::size_t(11));
    CHECK(!h.Redo(*r2));
}

TEST(History_SkipsIdenticalStatesAndNewChangeClearsRedo)
{
    History h;
    h.Push(State(u"a", 1));
    h.Push(State(u"a", 1));  // checkpoint without change
    CHECK_EQ(h.UndoSteps(), std::size_t(1));
    auto u = h.Undo(State(u"ab", 2));
    CHECK_EQ(u->doc.text, std::u16string(u"a"));
    h.Push(State(u"ax", 2));
    CHECK(!h.CanRedo());
    // checkpoint equal to the current state is skipped by undo
    History h2;
    h2.Push(State(u"x", 1));
    h2.Push(State(u"xy", 2));
    const auto undone = h2.Undo(State(u"xy", 2));
    CHECK(undone.has_value());
    CHECK_EQ(undone->doc.text, std::u16string(u"x"));
}

TEST(History_Limit)
{
    History h(3);
    for (int i = 0; i < 10; ++i) {
        h.Push(State(std::u16string(static_cast<std::size_t>(i), u'x'), 0));
    }
    CHECK_EQ(h.UndoSteps(), std::size_t(3));
}

TEST(Clipboard_Text)
{
    const auto doc = ImportHtml(u"<b>ab</b><img src='x'>c<br>d\r\n[pagebreak]\r\ne");
    CHECK_EQ(ToClipboardText(doc), std::u16string(u"abc\r\nd\r\ne"));
    CharStyle style;
    style.size = 40;
    const auto pasted = FromClipboardText(u"one\r\ntwo\x07", style, Align::kCenter);
    CHECK_EQ(pasted.text, std::u16string(u"one\ntwo"));
    CHECK_EQ(pasted.StyleAt(0).size, std::uint16_t(40));
    CHECK(pasted.ParagraphAlignAt(0) == Align::kCenter);
}

TEST(Model_SetDocumentKeepsView)
{
    BookModel b(std::u16string(100, u'x'), false);
    const Measurer m = [](const RichText&, std::size_t, std::size_t l) { return std::min<std::size_t>(10, l); };
    b.Paginate(m);
    b.TurnPage(2);
    b.TurnPage(2);
    b.SetDocument(RichText::Plain(std::u16string(60, u'y')), m);
    CHECK_EQ(b.PageCount(), std::size_t(6));
    CHECK_EQ(b.LeftPage(), std::size_t(4));
    CHECK_EQ(b.Text()[0], u'y');
}
