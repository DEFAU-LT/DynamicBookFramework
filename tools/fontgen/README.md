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
