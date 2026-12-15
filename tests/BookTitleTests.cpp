#include "Test.h"

#include "core/BookTitle.h"
#include "core/Utf.h"

using namespace core;

namespace
{
    std::string Title(std::u16string_view a_text, std::size_t a_max = kMaxTitleLength) { return ToUtf8(TitleFromText(a_text, a_max)); }
}

TEST(BookTitle_FirstWrittenLine)
{
    CHECK_EQ(Title(u"My Travels\nDay one: rain."), std::string("My Travels"));
    CHECK_EQ(Title(u"\n\n   \n  Falkreath  notes \nmore"), std::string("Falkreath notes"));
    CHECK_EQ(Title(u"\f￼ Recipes\n"), std::string("Recipes"));
    CHECK_EQ(Title(u""), std::string());
    CHECK_EQ(Title(u"  \n \f \n"), std::string());
}

TEST(BookTitle_LongLineCut)
{
    CHECK_EQ(Title(u"The adventures of a lost Bosmer in the Pale", 20), std::string("The adventures of a..."));
    CHECK_EQ(Title(u"Supercalifragilisticexpialidocious", 10), std::string("Supercalif..."));
    CHECK_EQ(Title(u"Exactly ten", 11), std::string("Exactly ten"));
    CHECK_EQ(Title(u"One, two, three, four", 9), std::string("One, two..."));
}
