# Sovngarde (Mist's Font Replacer; also Scribes of Skyrim's "Sovngarde" fontconfig)

Maps `$SkyrimBooks` to **Drukaatie Burti** (`Interface\fonts_drukaatieburti.swf`, DefineFont3, face
"Drukaatie burti") and keeps vanilla handwriting. Copies: DBF_Books (vanilla), DBF_Books2 (Drukaatie
Burti), DBF_Handwritten (vanilla).

    python tools/fontgen/make_book_fonts.py --books <fonts_en.swf>:SkyrimBooks_Gaelic ^
        --books "<Sovngarde>/Interface/fonts_drukaatieburti.swf:Drukaatie burti" ^
        --handwritten <fonts_en.swf>:SkyrimBooks_Handwritten_Bold BookFonts.swf

FOMOD: chosen when `Interface\fonts_drukaatieburti.swf` is installed. Scribes of Skyrim's other
fontconfig choices and the Oblivion Font replacer keep the vanilla book fonts: no patch.
