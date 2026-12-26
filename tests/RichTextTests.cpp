#include "Test.h"

#include "core/Html.h"
#include "core/RichText.h"

using namespace core;

namespace
{
    // What Flash returned in game for the probe (milestone 3 research, 2026-12-11).
    constexpr std::u16string_view kFlashProbeHtml =
        u"<TEXTFORMAT INDENT=\"0\" LEFTMARGIN=\"0\" RIGHTMARGIN=\"0\" LEADING=\"0\"><P ALIGN=\"LEFT\"><FONT FACE=\"$SkyrimBooks\" "
        u"SIZE=\"22\" COLOR=\"#000000\" KERNING=\"0\">AB<IMG SRC=\"img://Textures/Interface/Books/Illuminated_Letters/I_letter.png\" "
        u"WIDTH=\"57\" HEIGHT=\"36\" ALIGN=\"baseline\">CD</FONT></P></TEXTFORMAT><TEXTFORMAT INDENT=\"0\" LEFTMARGIN=\"0\" "
        u"RIGHTMARGIN=\"0\" LEADING=\"0\"><P ALIGN=\"CENTER\"><FONT FACE=\"$SkyrimBooks\" SIZE=\"40\" COLOR=\"#000000\" "
        u"KERNING=\"0\"><B>EF</B><B></B></FONT></P></TEXTFORMAT>";
}

TEST(Rich_ImportStylesAndAlign)
{
    const auto r = ImportHtml(u"<p align='center'><font size='40'>Title</font></p><p>Body <b>bold</b></p>");
    CHECK_EQ(r.text, std::u16string(u"Title\nBody bold"));
    CHECK_EQ(r.StyleAt(0).size, std::uint16_t(40));
    CHECK(r.ParagraphAlignAt(0) == Align::kCenter);
    CHECK(r.ParagraphAlignAt(6) == Align::kLeft);
    CHECK(!r.StyleAt(6).bold);
    CHECK(r.StyleAt(11).bold);
    CHECK_EQ(r.StyleAt(11).size, std::uint16_t(0));
}

TEST(Rich_ImportVanillaShapes)
{
    // newline right after <p> is an empty paragraph in Flash too
    const auto r = ImportHtml(u"<p align='center'>\r\nBy Someone\r\n</p>\r\n<font face='$HandwrittenFont'>note &amp; more</font>");
    CHECK_EQ(r.text, std::u16string(u"\nBy Someone\n\n\nnote & more"));
    CHECK(r.ParagraphAlignAt(1) == Align::kCenter);
    CHECK_EQ(r.StyleAt(r.Size() - 1).face, std::u16string(u"$HandwrittenFont"));
}

TEST(Rich_ImportImages)
{
    const auto r = ImportHtml(u"<img src='img://Textures/I.png' width='57' height='36'>n the beginning");
    CHECK_EQ(r.text[0], kImage);
    CHECK_EQ(r.ImageAt(0).src, std::u16string(u"img://Textures/I.png"));
    CHECK_EQ(r.ImageAt(0).width, std::uint16_t(57));
    CHECK_EQ(r.Size(), std::size_t(16));
}

TEST(Rich_ImportPageBreaks)
{
    CHECK_EQ(ImportHtml(u"one\r\n[pagebreak]\r\ntwo").text, std::u16string(u"one\ftwo"));
    CHECK_EQ(ImportHtml(u"one\r\n<pagebreak>\r\ntwo").text, std::u16string(u"one\ftwo"));
    CHECK_EQ(ImportHtml(u"a\r\n[pagebreak]\r\n[pagebreak]\r\nb").text, std::u16string(u"a\f\fb"));
    CHECK_EQ(ImportHtml(u"inline [pagebreak] stays").text, std::u16string(u"inline [pagebreak] stays"));
    const auto r = ImportHtml(u"<p align='right'>x</p>\r\n[pagebreak]\r\n<p align='center'>y</p>");
    CHECK_EQ(r.text, std::u16string(u"x\n\fy"));
    CHECK(r.ParagraphAlignAt(0) == Align::kRight);
    CHECK(r.ParagraphAlignAt(3) == Align::kCenter);
}

TEST(Rich_FlashProbeOutput)
{
    bool       ok = false;
    const auto r = ImportFlashPage(kFlashProbeHtml, u"AB CD\rEF\r", CharStyle{}, ok);
    CHECK(ok);
    CHECK_EQ(r.text, std::u16string(u"AB￼CD\nEF\n"));
    CHECK_EQ(r.ImageAt(2).width, std::uint16_t(57));
    CHECK(r.StyleAt(7).bold);
    CHECK_EQ(r.StyleAt(7).size, std::uint16_t(40));
    CHECK(r.ParagraphAlignAt(6) == Align::kCenter);
    CHECK_EQ(r.StyleAt(0).extra, std::u16string(u""));  // KERNING="0" is not formatting
}

TEST(Rich_FlashImplicitLastBreak)
{
    bool ok = false;
    auto r = ImportFlashPage(u"<P ALIGN=\"LEFT\">AB</P><P ALIGN=\"CENTER\">CD</P>", u"AB\rCD", CharStyle{}, ok);
    CHECK(ok);
    CHECK_EQ(r.text, std::u16string(u"AB\nCD"));
    CHECK(r.tailAlign == Align::kCenter);
}

TEST(Rich_FlashMismatchKeepsText)
{
    bool       ok = true;
    CharStyle  fallback;
    fallback.face = u"$SkyrimBooks";
    const auto r = ImportFlashPage(u"<P>totally different</P>", u"typed text\rline 2", fallback, ok);
    CHECK(!ok);
    CHECK_EQ(r.text, std::u16string(u"typed text\nline 2"));
    CHECK_EQ(r.StyleAt(0).face, std::u16string(u"$SkyrimBooks"));
}

TEST(Rich_ExportImportRoundTrip)
{
    const auto src = ImportHtml(
        u"<p align='center'><font face='$HandwrittenFont' size='40' color='#3F2A10'>T&lt;i&gt;tle</font></p>"
        u"<p align='right'><img src='img://x \"q\".png' width='10'><i>it</i> <u>u</u> <font letterspacing='-1'>ls</font></p>\r\n\r\nend");
    bool       ok = false;
    const auto back = ImportFlashPage(ExportHtml(src), FlashPlainText(src, 0, src.Size()), CharStyle{}, ok);
    CHECK(ok);
    CHECK(back.SameContent(src));
}

TEST(Rich_ReplaceAndSlice)
{
    auto doc = ImportHtml(u"<p align='center'>aaa</p><p align='right'>bbb</p>ccc");
    CHECK_EQ(doc.text, std::u16string(u"aaa\nbbb\nccc"));
    const auto page = doc.Slice(4, 9);  // "bbb\nc"
    CHECK_EQ(page.text, std::u16string(u"bbb\nc"));
    CHECK(page.ParagraphAlignAt(0) == Align::kRight);
    CHECK(page.tailAlign == Align::kLeft);

    auto edited = ImportHtml(u"<p align='right'><b>BB</b></p>c", false);  // user edit of that page
    doc.Replace(4, 9, edited);
    CHECK_EQ(doc.text, std::u16string(u"aaa\nBB\nccc"));
    CHECK(doc.StyleAt(4).bold);
    CHECK(doc.ParagraphAlignAt(4) == Align::kRight);
    CHECK(doc.ParagraphAlignAt(0) == Align::kCenter);
    CHECK(!doc.StyleAt(8).bold);
}

TEST(Rich_CompactDropsUnused)
{
    auto doc = ImportHtml(u"<b>x</b>y");
    doc.Replace(0, 1, ImportHtml(u"z"));
    doc.Compact();
    CHECK_EQ(doc.styles.size(), std::size_t(1));
}

TEST(Rich_InkMarksRoundTrip)
{
    const auto src = ImportHtml(u"keep <a href='dbf:cross'>crossed</a> and <A HREF=\"dbf:black\"><b>blacked</b></A> <a href='http://x'>link</a>");
    CHECK(src.StyleAt(5).ink == InkMark::kCrossed);
    CHECK(src.StyleAt(17).ink == InkMark::kBlacked && src.StyleAt(17).bold);
    CHECK(src.StyleAt(25).ink == InkMark::kNone);
    bool       ok = false;
    const auto back = ImportFlashPage(ExportHtml(src), FlashPlainText(src, 0, src.Size()), CharStyle{}, ok);
    CHECK(ok);
    CHECK(back.SameContent(src));
}

TEST(Rich_BoldItalicUseEmbeddedCopies)
{
    const auto doc = ImportHtml(u"plain <b>bold</b> <font face='$HandwrittenFont'><i>hand</i></font> <font face='$SkyrimBooks'>x</font>");
    const auto html = ExportHtml(doc);
    CHECK(html.find(u"FACE=\"DBF_Books\"><B>bold") != std::u16string::npos);
    CHECK(html.find(u"FACE=\"DBF_Handwritten\"><I>hand") != std::u16string::npos);
    CHECK(html.find(u"$SkyrimBooks") == std::u16string::npos);  // the default face needs no tag
    CHECK(doc.StyleAt(17).face.empty());                        // "$SkyrimBooks" is the page default
    // what Flash gives back (our face names) reads as the vanilla faces again
    bool       ok = false;
    const auto back = ImportFlashPage(html, FlashPlainText(doc, 0, doc.Size()), CharStyle{}, ok);
    CHECK(ok);
    CHECK(back.SameContent(doc));
    CHECK_EQ(back.StyleAt(12).face, std::u16string(u"$HandwrittenFont"));

    // a font mod replaced the book font: bold stays in the player's font (no DBF_Books)
    const auto modded = ExportHtml(doc, 0, doc.Size(), ExportOptions{ false, true });
    CHECK(modded.find(u"DBF_Books") == std::u16string::npos);
    CHECK(modded.find(u"<B>bold") != std::u16string::npos);
    CHECK(modded.find(u"DBF_Handwritten") != std::u16string::npos);
}

TEST(Rich_FontPatchCopies)
{
    // a font patch with several copies: book.swf names the matching one (Quill's Asteroidea: DBF_Books3)
    const auto doc = ImportHtml(u"plain <b>bold</b> <font face='$HandwrittenFont'><i>hand</i></font>");
    ExportOptions options;
    options.booksFace = u"DBF_Books3";
    options.handwrittenFace = u"DBF_Handwritten2";
    const auto html = ExportHtml(doc, 0, doc.Size(), options);
    CHECK(html.find(u"FACE=\"DBF_Books3\"><B>bold") != std::u16string::npos);
    CHECK(html.find(u"FACE=\"DBF_Handwritten2\"><I>hand") != std::u16string::npos);
    // read back from Flash: the vanilla faces again
    bool       ok = false;
    const auto back = ImportFlashPage(html, FlashPlainText(doc, 0, doc.Size()), CharStyle{}, ok);
    CHECK(ok);
    CHECK(back.SameContent(doc));
}

TEST(Html_WholeBookRoundTrip)
{
    // what the API hands to other mods must read back identically
    RichText doc;
    CharStyle bold;
    bold.bold = true;
    CharStyle ink;
    ink.ink = InkMark::kCrossed;
    doc.AppendText(u"Day one. ", {});
    doc.AppendText(u"Important", bold);
    doc.AppendTerminator(kParagraph, Align::kCenter);
    doc.AppendImage({ u"img://textures/map.dds", 120, 60 });
    doc.AppendTerminator(kPageBreak, Align::kLeft);
    doc.AppendText(u"Day two, a < b & \"quotes\". ", {});
    doc.AppendText(u"mistake", ink);
    const auto html = ExportHtml(doc, 0, doc.Size(), kBookExport);
    CHECK(html.find(u"DBF_Books") == std::u16string::npos);
    CHECK(html.find(u"[pagebreak]") != std::u16string::npos);
    const auto back = ImportHtml(html);
    CHECK(back.SameContent(doc));
    CHECK_EQ(back.text, doc.text);
}

// Enter right after, before and between pictures and text (BookSession::NewParagraphInText)
TEST(Rich_NewLineBesidePicture)
{
    const auto doc = ImportHtml(u"<p align='center'>ab<img src='img://textures\\x.png' width='300' height='225'>cd</p>");
    for (std::size_t at = 0; at <= doc.Size(); ++at) {
        RichText line;
        line.AppendTerminator(kParagraph, doc.ParagraphAlignAt(at));
        line.tailAlign = doc.ParagraphAlignAt(at);
        auto changed = doc;
        changed.Replace(at, at, line);
        CHECK_EQ(changed.Size(), doc.Size() + 1);
        CHECK(changed.text[at] == kParagraph);
        const auto image = changed.text.find(kImage);
        CHECK(image != std::u16string::npos);
        CHECK_EQ(changed.ImageAt(image).width, std::uint16_t(300));
        CHECK(changed.ParagraphAlignAt(0) == Align::kCenter);
        CHECK(changed.ParagraphAlignAt(changed.Size()) == Align::kCenter);
        if (at < doc.Size()) {  // an empty last line: a plain ImportHtml drops it, picture or not
            CHECK(ImportHtml(ExportHtml(changed)).SameContent(changed));
        }
    }
}

// GetText -> SetText gives the same book, empty lines and pages at the end included
TEST(Rich_BookCopyIsExact)
{
    for (const std::u16string end : { u"", u"P", u"B", u"PP", u"PPP", u"BB", u"PBPB", u"BxP", u"PB" }) {
        RichText doc = ImportHtml(u"<p align='center'><font color='#7A1F1A'>ab</font><img src='img://x.png' width='30' height='20'></p>");
        for (const auto c : end) {
            if (c == u'x') {
                doc.AppendText(u"x", CharStyle{});
            } else {
                doc.AppendTerminator(c == u'B' ? kPageBreak : kParagraph, Align::kCenter);
            }
        }
        doc.tailAlign = Align::kRight;
        const auto copy = ImportBook(ExportHtml(doc, 0, doc.Size(), kBookExport));
        CHECK_EQ(copy.text, doc.text);
        CHECK(copy.SameContent(doc));
    }
    const RichText empty;
    CHECK(ImportBook(ExportHtml(empty, 0, 0, kBookExport)).SameContent(empty));
    CHECK_EQ(ImportBook(u"<p>ab</p>\n\n<p></p>[pagebreak]\n").text, std::u16string(u"ab"));  // a game book: trimmed
}
