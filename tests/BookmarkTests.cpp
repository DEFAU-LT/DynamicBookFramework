#include "Test.h"

#include "core/Bookmarks.h"
#include "core/SaveFormat.h"

using namespace core;

namespace
{
    Bookmarks Marks(std::initializer_list<std::size_t> a_positions)
    {
        Bookmarks marks;
        for (const auto p : a_positions) {
            Insert(marks, { p, u"", 0 });
        }
        return marks;
    }
}

TEST(Bookmarks_InsertSorted)
{
    Bookmarks marks;
    CHECK_EQ(Insert(marks, { 50, u"b", 0 }), std::size_t(0));
    CHECK_EQ(Insert(marks, { 10, u"a", 0 }), std::size_t(0));
    CHECK_EQ(Insert(marks, { 90, u"c", 0 }), std::size_t(2));
    CHECK_EQ(marks[1].label, std::u16string(u"b"));
}

TEST(Bookmarks_FollowEdits)
{
    const std::u16string before = u"Chapter one. Chapter two. Chapter three.";
    //                               0             13            26

    // writing on an earlier page: later bookmarks move with their text
    auto marks = Marks({ 0, 26 });
    FollowEdit(marks, before, u"Chapter one. More words. Chapter two. Chapter three.");
    CHECK_EQ(marks[0].position, std::size_t(0));
    CHECK_EQ(marks[1].position, std::size_t(38));  // still "Chapter three."

    // typing or pressing Enter exactly at a bookmark: it goes along with "Chapter two.", whatever the
    // letters (even ones that repeat the text around, which makes the place of the edit ambiguous)
    for (const std::u16string typed : { u"Day 4. ", u"\n\n\n", u"C", u"Chap", u"Chapter one. ", u"e", u" " }) {
        auto at = Marks({ 13 });
        std::u16string after = before;
        after.insert(13, typed);
        FollowEdit(at, before, after);
        CHECK_EQ(at[0].position, 13 + typed.size());
    }

    // typing at the end of the book where the bookmark is (hardcore / journals): it stays at the
    // start of the new entry
    auto end = Marks({ before.size() });
    FollowEdit(end, before, before + u" Day 5. Rain.");
    CHECK_EQ(end[0].position, before.size());

    // deleting text before a bookmark, with repeating letters ("two" / "three")
    auto deleted = Marks({ 13, 26 });
    FollowEdit(deleted, before, u"Chapter one. Chapter three.");
    CHECK(deleted[0].position <= std::size_t(13));   // its text is gone: where it was
    CHECK_EQ(deleted[1].position, std::size_t(13));  // still "Chapter three."

    // the bookmarked text replaced: the bookmark stays at the start of the replacement
    auto replaced = Marks({ 13 });
    FollowEdit(replaced, before, u"Chapter one. Part 2. Chapter three.");
    CHECK_EQ(replaced[0].position, std::size_t(13));

    // the whole text replaced: never past the end
    auto all = Marks({ 26 });
    FollowEdit(all, before, u"x");
    CHECK_EQ(all[0].position, std::size_t(0));

    // unchanged text: unchanged bookmarks
    auto same = Marks({ 5, 13 });
    FollowEdit(same, before, before);
    CHECK_EQ(same[1].position, std::size_t(13));
}

TEST(Bookmarks_SaveRoundTrip)
{
    std::vector<StoredBookmarks> books(2);
    books[0].formID = 0x0009F267;
    books[0].marks = { { 12, u"Wine été", 0xAA2020 }, { 3000, u"", 0 } };
    books[1].formID = 0xFE001234;
    const auto bytes = EncodeBookmarks(books);
    const auto back = DecodeBookmarks(bytes, kBookmarksVersion);
    CHECK(back.has_value());
    CHECK_EQ(back->size(), std::size_t(2));
    CHECK(back->at(0).marks == books[0].marks);
    CHECK_EQ(back->at(1).formID, std::uint32_t(0xFE001234));
    CHECK(!DecodeBookmarks(std::span(bytes).first(bytes.size() - 1), kBookmarksVersion));
    CHECK(!DecodeBookmarks(bytes, 99));
}

TEST(CreatedBooks_SaveRoundTrip)
{
    const std::vector<CreatedBook> books = { { 0xFF000801, 0x0009F267, u"Journal of K\u00e1ra" }, { 0xFF000802, 0, u"" } };
    const auto                     bytes = EncodeCreatedBooks(books);
    const auto                     back = DecodeCreatedBooks(bytes, kCreatedBooksVersion);
    CHECK(back.has_value());
    CHECK(*back == books);
    CHECK(!DecodeCreatedBooks(std::span(bytes).first(bytes.size() - 2), kCreatedBooksVersion));
}
