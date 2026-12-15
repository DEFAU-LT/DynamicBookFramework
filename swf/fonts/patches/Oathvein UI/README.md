# Oathvein UI

Oathvein UI maps `$SkyrimBooks` to **Trattatello** (`Interface\font_trattatello.swf`, DefineFont2) and
keeps vanilla `SkyrimBooks_Handwritten_Bold` for `$HandwrittenFont`. `BookFonts.swf` here holds our
bold/italic copies of those two, so bold and italic show in Trattatello with this overhaul. Made with:

    python tools/fontgen/make_book_fonts.py --books "<Oathvein UI>/Interface/font_trattatello.swf:Trattatello" ^
        --handwritten "<fonts_en.swf>:SkyrimBooks_Handwritten_Bold" BookFonts.swf

(then zlib-compressed to CWS). build-swf.cmd builds `dist/patches/Oathvein UI/Interface/book.swf` from it.
