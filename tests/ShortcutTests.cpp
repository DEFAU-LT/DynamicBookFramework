#include "Test.h"

#include "core/Shortcut.h"

using namespace core;

TEST(Shortcut_Parse)
{
    const auto b = ParseShortcut("Ctrl+B");
    CHECK(b.has_value());
    CHECK_EQ(b->key, char32_t(U'b'));
    CHECK(!b->shift && !b->alt);

    const auto z = ParseShortcut(" ctrl + shift + z ");
    CHECK(z.has_value() && z->shift && z->key == U'z');

    CHECK(ParseShortcut("Control+Alt+7").has_value());
    CHECK(!ParseShortcut("B"));            // no Ctrl: would type a letter
    CHECK(!ParseShortcut("Shift+B"));      // no Ctrl
    CHECK(!ParseShortcut("Ctrl+F1"));      // only one letter or digit
    CHECK(!ParseShortcut("Ctrl+Meta+B"));  // unknown modifier
    CHECK(!ParseShortcut(""));
}

TEST(Shortcut_RoundTripAndKeys)
{
    for (const char* text : { "Ctrl+B", "Ctrl+Shift+Z", "Ctrl+Alt+7" }) {
        CHECK_EQ(ToString(*ParseShortcut(text)), std::string(text));
    }
    CHECK_EQ(ShortcutKey(U'Z'), char32_t(U'z'));
    CHECK_EQ(ShortcutKey(0x1A), char32_t(U'z'));  // Ctrl+Z as a control character
    CHECK_EQ(ShortcutKey(U'7'), char32_t(U'7'));
}
