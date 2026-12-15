# Quill - Realistic Font Replacer (every choice of its installer)

Quill's installer offers 3 book fonts and 3 handwritings (only fontconfig.txt differs between its
choices, so an installer cannot tell them apart): this one patch holds all of them and book.swf
uses the copies whose widths match what `$SkyrimBooks` / `$HandwrittenFont` map to.

| copy | font | Quill file |
|---|---|---|
| DBF_Books | SkyrimBooks_Gaelic (vanilla) | fonts_en.swf |
| DBF_Books2 | 12th Jhd. Medieval Font (its default) | upperhandwritten.swf |
| DBF_Books3 | Asteroidea | asteroidea.swf |
| DBF_Books4 | Valley Forge Bold | valleyforgeb.swf |
| DBF_Handwritten | SkyrimBooks_Handwritten_Bold (vanilla) | fonts_en.swf |
| DBF_Handwritten2 | Valley Forge Italic (its default) | valleyforgei.swf |
| DBF_Handwritten3 | Rosemary Roman | rosemary roman.swf |
| DBF_Handwritten4 | Spartwell | spartwell.swf |

    python tools/fontgen/make_book_fonts.py --books <fonts_en.swf>:SkyrimBooks_Gaelic ^
        --books "<Quill>/fontlib/upperhandwritten.swf:12th Jhd. Medieval Font" ^
        --books "<Quill>/fontlib/asteroidea.swf:Asteroidea" --books "<Quill>/fontlib/valleyforgeb.swf:Valley Forge Bold" ^
        --handwritten <fonts_en.swf>:SkyrimBooks_Handwritten_Bold ^
        --handwritten "<Quill>/fontlib/valleyforgei.swf:Valley Forge Italic" ^
        --handwritten "<Quill>/fontlib/rosemary roman.swf:Rosemary Roman" ^
        --handwritten "<Quill>/fontlib/spartwell.swf:Spartwell" BookFonts.swf

FOMOD: chosen when `Interface\upperhandwritten.swf` is installed.
