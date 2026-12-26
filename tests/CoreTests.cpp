#include "Test.h"

#include "core/BookModel.h"
#include "core/Utf.h"

using namespace core;

namespace
{
    // Fake layout: every page holds exactly N units.
    Measurer FixedPage(std::size_t a_n)
    {
        return [a_n](const RichText&, std::size_t, std::size_t a_length) { return std::min(a_n, a_length); };
    }

    // Fake layout with lines: a page holds a_lines lines, a line ends at '\n' or after a_width units.
    Measurer Lines(std::size_t a_width, std::size_t a_lines)
    {
        return [=](const RichText& a_doc, std::size_t a_start, std::size_t a_length) {
            const std::u16string_view t = std::u16string_view(a_doc.text).substr(a_start, a_length);
            std::size_t i = 0;
            for (std::size_t line = 0; line < a_lines && i < t.size(); ++line) {
                std::size_t col = 0;
                while (i < t.size() && col < a_width && t[i] != u'\n') {
                    ++i;
                    ++col;
                }
                if (i < t.size() && t[i] == u'\n') {
                    ++i;
                }
            }
            return i;
        };
    }
}

// ---------------------------------------------------------------- Utf

TEST(Utf_RoundTrip)
{
    const std::string s = "Hello \xC3\xA9\xE2\x82\xAC \xF0\x9F\x93\x96";  // é € 📖
    const auto        w = ToUtf16(s);
    CHECK_EQ(w.size(), std::size_t(11));
    CHECK_EQ(ToUtf8(w), s);
    CHECK_EQ(CountCodePoints(w), std::size_t(10));
    CHECK_EQ(CodePointsToUnits(w, 10), std::size_t(11));
    CHECK_EQ(CodePointsToUnits(w, 6), std::size_t(6));
}

TEST(Utf_InvalidBytes)
{
    CHECK_EQ(ToUtf16("a\xFF" "b"), std::u16string(u"a�b"));
    CHECK_EQ(ToUtf16("\xC3"), std::u16string(u"�"));
}

// ---------------------------------------------------------------- Pagination

TEST(Paginate_Empty)
{
    BookModel b(u"", false);
    b.Paginate(FixedPage(10));
    CHECK_EQ(b.PageCount(), std::size_t(1));
    CHECK_EQ(b.PageText(0), std::u16string(u""));
}

TEST(Paginate_Fixed)
{
    BookModel b(u"abcdefghijklmnopqrstuvwxy", false);  // 25
    b.Paginate(FixedPage(10));
    CHECK_EQ(b.PageCount(), std::size_t(3));
    CHECK_EQ(b.PageText(2), std::u16string(u"uvwxy"));
}

TEST(Paginate_ForcedBreaks)
{
    BookModel b(u"ab\fcd\f\fef", false);
    b.Paginate(FixedPage(10));
    CHECK_EQ(b.PageCount(), std::size_t(4));
    CHECK_EQ(b.PageText(0), std::u16string(u"ab"));
    CHECK_EQ(b.PageText(1), std::u16string(u"cd"));
    CHECK_EQ(b.PageText(2), std::u16string(u""));
    CHECK_EQ(b.PageText(3), std::u16string(u"ef"));
}

// "Start a new page" at the end of the book: the new page is there at once, and Backspace on it takes it away
TEST(Paginate_BreakAtTheEnd)
{
    BookModel b(u"ab", false);
    b.Paginate(FixedPage(10));
    RichText brk;
    brk.AppendTerminator(kPageBreak, Align::kLeft);
    b.ReplaceRange(2, 2, brk, FixedPage(10));
    CHECK_EQ(b.PageCount(), std::size_t(2));
    CHECK_EQ(b.PageOf(3), std::size_t(1));
    CHECK_EQ(b.PageEnd(0), std::size_t(2));
    b.ReplacePage(1, u"cd", FixedPage(10));
    CHECK_EQ(b.Text(), std::u16string(u"ab\fcd"));
    b.ReplacePage(1, u"", FixedPage(10));
    CHECK_EQ(b.PageCount(), std::size_t(2));
    b.ReplaceRange(2, 3, RichText{}, FixedPage(10));
    CHECK_EQ(b.PageCount(), std::size_t(1));
    CHECK_EQ(b.Text(), std::u16string(u"ab"));
}

TEST(Paginate_MeasurerAlwaysProgresses)
{
    BookModel b(u"abc", false);
    b.Paginate([](const RichText&, std::size_t, std::size_t) { return std::size_t(0); });
    CHECK_EQ(b.PageCount(), std::size_t(3));
}

TEST(Paginate_Lines)
{
    BookModel b(u"aaaa bbbb\ncc\ndddd eeee ffff", false);
    b.Paginate(Lines(5, 2));  // "aaaa " "bbbb\n" | "cc\n" "dddd " | "eeee " "ffff"
    CHECK_EQ(b.PageCount(), std::size_t(3));
    CHECK_EQ(b.PageText(0), std::u16string(u"aaaa bbbb\n"));
    CHECK_EQ(b.PageText(1), std::u16string(u"cc\ndddd "));
}

// ---------------------------------------------------------------- Editing

TEST(Edit_ReflowsFollowingPages)
{
    BookModel b(u"0123456789abcdefghij\fZZ", false);
    b.Paginate(FixedPage(10));
    CHECK_EQ(b.PageCount(), std::size_t(3));
    b.ReplacePage(0, u"0123456789XXXXX", FixedPage(10));  // page 0 grows by 5
    CHECK_EQ(b.Text(), std::u16string(u"0123456789XXXXXabcdefghij\fZZ"));
    CHECK_EQ(b.PageCount(), std::size_t(4));
    CHECK_EQ(b.PageText(1), std::u16string(u"XXXXXabcde"));
    CHECK_EQ(b.PageText(2), std::u16string(u"fghij"));
    CHECK_EQ(b.PageText(3), std::u16string(u"ZZ"));
}

TEST(Edit_KeepsForcedBreakAndNormalizes)
{
    BookModel b(u"ab\fcd", false);
    b.Paginate(FixedPage(10));
    b.ReplacePage(0, u"x\ry\r\nz\f", FixedPage(10));
    CHECK_EQ(b.Text(), std::u16string(u"x\ny\nz\fcd"));
    CHECK_EQ(b.PageCount(), std::size_t(2));
}

// ---------------------------------------------------------------- Range edits / page lookup

TEST(Range_PageOf)
{
    BookModel b(u"0123456789abcdefghij\fZZ", false);
    b.Paginate(FixedPage(10));  // [0,10) [10,20) \f [21,23)
    CHECK_EQ(b.PageOf(0), std::size_t(0));
    CHECK_EQ(b.PageOf(9), std::size_t(0));
    CHECK_EQ(b.PageOf(10), std::size_t(1));                 // boundary: start of the next page by default
    CHECK_EQ(b.PageOf(10, std::size_t(0)), std::size_t(0));  // ...or end of the previous one if preferred
    CHECK_EQ(b.PageOf(20), std::size_t(1));                 // on the forced break: end of page 1
    CHECK_EQ(b.PageOf(21), std::size_t(2));
    CHECK_EQ(b.PageOf(99), std::size_t(2));
}

TEST(Range_DeleteAcrossPageBoundaryPullsTextBack)
{
    BookModel b(u"0123456789abcdefghij", false);
    b.Paginate(FixedPage(10));
    b.ReplaceRange(9, 10, RichText{}, FixedPage(10));  // backspace at the start of page 1
    CHECK_EQ(b.Text(), std::u16string(u"012345678abcdefghij"));
    CHECK_EQ(b.PageText(0), std::u16string(u"012345678a"));  // page 0 refilled from page 1
    CHECK_EQ(b.PageCount(), std::size_t(2));
}

TEST(Range_DeletingPageBreakJoinsPages)
{
    BookModel b(u"ab\fcd", false);
    b.Paginate(FixedPage(10));
    CHECK_EQ(b.PageCount(), std::size_t(2));
    b.ReplaceRange(2, 3, RichText{}, FixedPage(10));
    CHECK_EQ(b.PageCount(), std::size_t(1));
    CHECK_EQ(b.PageText(0), std::u16string(u"abcd"));
}

TEST(View_Visible)
{
    BookModel book(std::u16string(100, u'x'), false);
    book.Paginate(FixedPage(10));
    CHECK(book.IsVisible(0) && book.IsVisible(1) && !book.IsVisible(2));
    BookModel note(std::u16string(30, u'x'), true);
    note.Paginate(FixedPage(10));
    CHECK(note.IsVisible(0) && !note.IsVisible(1));
}

// ---------------------------------------------------------------- View (must match vanilla BookMenu.as)

TEST(View_BookWindow)
{
    BookModel b(std::u16string(100, u'x'), false);
    b.Paginate(FixedPage(10));  // 10 pages
    CHECK(!b.TurnPage(-2));
    CHECK(b.TurnPage(2));
    CHECK_EQ(b.LeftPage(), std::size_t(2));
    CHECK_EQ(b.SetIndex(), std::size_t(0));  // still inside the 4-slot window
    CHECK(b.TurnPage(2));
    CHECK_EQ(b.SetIndex(), std::size_t(2));  // left=4 >= 0+4 -> window moves by 2
    CHECK_EQ(*b.PageForSlot(0), std::size_t(2));
    CHECK_EQ(*b.SlotForPage(4), std::size_t(2));
    CHECK(b.TurnPage(-2));
    CHECK_EQ(b.SetIndex(), std::size_t(2));
    CHECK(b.TurnPage(-2));
    CHECK_EQ(b.SetIndex(), std::size_t(0));
    for (int i = 0; i < 4; ++i) {
        CHECK(b.TurnPage(2));
    }
    CHECK_EQ(b.LeftPage(), std::size_t(8));
    CHECK(!b.TurnPage(2));  // page 10 does not exist
    CHECK(!b.PageForSlot(4));
}

TEST(View_NoteWindow)
{
    BookModel b(std::u16string(30, u'x'), true);
    b.Paginate(FixedPage(10));  // 3 pages
    CHECK(b.TurnPage(1));
    CHECK_EQ(b.SetIndex(), std::size_t(1));  // notes: max turnable 1
    CHECK(b.TurnPage(1));
    CHECK(!b.TurnPage(1));
    b.PrepForClose();
    CHECK_EQ(b.SetIndex(), b.LeftPage());
}

// ---------------------------------------------------------------- Save format

#include "core/Html.h"
#include "core/SaveFormat.h"

TEST(Save_RoundTrip)
{
    std::vector<StoredBook> books(2);
    books[0].formID = 0x0001ACC7;
    books[0].doc = ImportHtml(u"<p align='center'><font face='$HandwrittenFont' size='40'>Beggar <a href='dbf:black'>\u00e9</a></font></p>"
                              u"<img src='img://x.png' width='5'><b>Prince</b>\r\n[pagebreak]\r\npage 2");
    books[1].formID = 0xFF000801;
    const auto bytes = EncodeBooks(books);
    const auto back = DecodeBooks(bytes, kSaveFormatVersion);
    CHECK(back.has_value());
    CHECK_EQ(back->size(), std::size_t(2));
    CHECK_EQ((*back)[0].formID, std::uint32_t(0x0001ACC7));
    CHECK((*back)[0].doc.SameContent(books[0].doc));
    CHECK((*back)[1].doc.SameContent(books[1].doc));
}

TEST(Save_ReadsVersion1)
{
    // milestone 2 saves: count, { formID, utf8 text }
    const std::vector<std::uint8_t> v1{ 1, 0, 0, 0, 0xC7, 0xAC, 0x01, 0x00, 4, 0, 0, 0, 'a', '\n', '\f', 'b' };
    const auto                      back = DecodeBooks(v1, 1);
    CHECK(back.has_value());
    CHECK_EQ((*back)[0].doc.text, std::u16string(u"a\n\fb"));
}

TEST(Save_RejectsCorruptData)
{
    std::vector<StoredBook> one(1);
    one[0].doc = ImportHtml(u"<b>hello</b>");
    auto bytes = EncodeBooks(one);
    CHECK(!DecodeBooks(std::span(bytes).first(bytes.size() - 1), kSaveFormatVersion));  // truncated
    bytes.push_back(0);
    CHECK(!DecodeBooks(bytes, kSaveFormatVersion));  // trailing byte
    CHECK(!DecodeBooks(bytes, 99));                  // unknown version
    const std::vector<std::uint8_t> huge{ 0xFF, 0xFF, 0xFF, 0x7F };
    CHECK(!DecodeBooks(huge, kSaveFormatVersion));   // absurd count
    CHECK(DecodeBooks(EncodeBooks({}), kSaveFormatVersion)->empty());
}
