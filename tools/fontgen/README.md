# fontgen

Skyrim ships its book fonts (SkyrimBooks_Gaelic, SkyrimBooks_Handwritten_Bold) in Normal style only,
so `<b>` / `<i>` in books show nothing. `make_book_fonts.py` builds our own copies from the vanilla
glyphs and writes them to `swf/fonts/BookFonts.swf`:

| name | styles |
|---|---|
| DBF_Books | Normal, Bold, Italic, BoldItalic (from SkyrimBooks_Gaelic) |
| DBF_Handwritten | Normal, Bold, Italic, BoldItalic (from SkyrimBooks_Handwritten_Bold) |

- italic: 12 degree slant (exact for quadratic outlines)
- bold: outline grown by EM/30 like FreeType's FT_Outline_EmboldenXY, advance widened

`swf/build-swf.ps1` passes the file to SwfSplice (`--fonts`), which adds the fonts to book.swf.
core/Html.cpp writes bold/italic runs of the book fonts with these face names; book.swf
(ToggleFormat/StyledFont) does the same while typing. fontconfig.txt is not touched.

Regenerate (needs Python 3; Pillow only for the preview):

    python make_book_fonts.py <fonts_en.swf from Skyrim - Interface.bsa> BookFonts.swf preview.png

then compress it (or keep it uncompressed: SwfSplice reads both) and copy it to swf/fonts/.

UI overhauls that map `$SkyrimBooks` / `$HandwrittenFont` to other fonts (see their fontconfig.txt) get
the same copies made from their fonts, which may be DefineFont2 (converted to DefineFont3 units):

    python make_book_fonts.py --books "<overhaul font swf>:<font name>" ^
        --handwritten "<fonts_en.swf or overhaul swf>:<font name>" BookFonts.swf preview.png

Put the result in `swf/fonts/patches/<overhaul>/BookFonts.swf`; build-swf builds a book.swf from it
(`dist/patches/<overhaul>/Interface/book.swf`). That book.swf is the overhaul's patch.

A font mod whose installer offers several fonts gets one patch with all of them: repeat --books /
--handwritten (vanilla first). They are named DBF_Books, DBF_Books2... and book.swf uses the one whose
width matches the mapped font. The patches and their commands: swf/fonts/patches/<name>/README.md.
Fonts with glyph advances too wide for bold are clamped (Rosemary Roman).
