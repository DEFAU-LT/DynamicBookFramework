# Trattatello (Oathvein UI, Edge UI, Norden UI, Vel'dun UI)

These overhauls map `$SkyrimBooks` to **Trattatello** (`Interface\font_trattatello.swf`, DefineFont2,
the same file in all four: sha256 fd56fe77...5d39a4) and keep vanilla `SkyrimBooks_Handwritten_Bold`
for `$HandwrittenFont`. `BookFonts.swf` holds our bold/italic copies: DBF_Books (vanilla Gaelic, for
players whose fontconfig ends up vanilla), DBF_Books2 (Trattatello), DBF_Handwritten (vanilla).
book.swf uses the copy whose width matches what `$SkyrimBooks` maps to (BookMenu.MatchingCopy).

    python tools/fontgen/make_book_fonts.py --books <fonts_en.swf>:SkyrimBooks_Gaelic ^
        --books "<overhaul>/Interface/font_trattatello.swf:Trattatello" ^
        --handwritten <fonts_en.swf>:SkyrimBooks_Handwritten_Bold BookFonts.swf

(then zlib-compressed to CWS). FOMOD: chosen when `Interface\font_trattatello.swf` is installed.
No patch is needed for Untarnished UI (vanilla `SkyrimBooks_Gaelic`), Dragonborn UI and NORDIC UI
(no fontconfig.txt).
