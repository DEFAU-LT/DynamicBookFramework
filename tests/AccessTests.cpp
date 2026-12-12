#include "Test.h"

#include "core/Access.h"

using namespace core;

TEST(Access_HasWriting)
{
    CHECK(!HasWriting(RichText::Plain(u"")));
    CHECK(!HasWriting(RichText::Plain(u"  \n\n \f")));
    CHECK(HasWriting(RichText::Plain(u"\n a")));
    RichText picture;
    picture.AppendImage({ u"img://textures/map.dds", 200, 100 });
    CHECK(HasWriting(picture));
}

TEST(Access_LockedLength)
{
    const auto original = RichText::Plain(u"The Lusty Argonian Maid\n\n");
    // untouched: everything up to the last visible character
    CHECK_EQ(LockedLength(original, original), std::size_t(23));
    // the player wrote after it
    CHECK_EQ(LockedLength(original, RichText::Plain(u"The Lusty Argonian Maid\n\nMy notes")), std::size_t(23));
    // edited freely before the setting changed: only the untouched start is locked
    CHECK_EQ(LockedLength(original, RichText::Plain(u"The Lazy Argonian Maid")), std::size_t(5));
    // blank books lock nothing
    CHECK_EQ(LockedLength(RichText::Plain(u"\n \n"), RichText::Plain(u"hello")), std::size_t(0));
}
