#include "Test.h"

#include "core/OldBooks.h"

using namespace core::OldBooks;

TEST(OldBooks_Mappings)
{
    const auto m = ParseMappings("[Settings]\nx=1\n[books]\nMy Journal = my journal.txt\r\n; a comment\nSecond Book=\"second.txt\"\n[Other]\nNo = no.txt\n");
    CHECK_EQ(m.size(), std::size_t{ 2 });
    CHECK_EQ(m[0].title, std::string("My Journal"));
    CHECK_EQ(m[0].file, std::string("my journal.txt"));
    CHECK_EQ(m[1].file, std::string("second.txt"));
}

TEST(OldBooks_HistoryAndChain)
{
    const char* log =
        "ID=\"Save1_578E7C17_0_56_Prison_000021_1\" TIMELINE=\"t1\" PARENT=\"@j\x01z\"\n"
        "ID=\"Save2_578E7C17_0_56_Prison_000023_1\" TIMELINE=\"t1\" PARENT=\"Save1_578E7C17_0_56_Prison_000021_1\"\n"
        "ID=\"Save3_578E7C17_0_56_Prison_000038_1\" TIMELINE=\"t1\" PARENT=\"Save2_578E7C17_0_56_Prison_000023_1\"\n"
        "ID=\"Save9_578E7C17_0_56_Other_000040_1\" TIMELINE=\"t2\" PARENT=\"Save1_578E7C17_0_56_Prison_000021_1\"\n";
    const auto history = ParseHistory(log);
    CHECK_EQ(history.size(), std::size_t{ 4 });
    CHECK(history[0].parent.empty());  // garbage parent dropped
    CHECK_EQ(CharacterOf(history[2].id), std::string("578E7C17"));
    const auto chain = Chain(history, "Save3_578E7C17_0_56_Prison_000038_1.ess");
    CHECK_EQ(chain.size(), std::size_t{ 3 });
    CHECK(chain.contains("Save1_578E7C17_0_56_Prison_000021_1"));
    CHECK(!chain.contains("Save9_578E7C17_0_56_Other_000040_1"));
}

TEST(OldBooks_AssembleKeepsTheChainsBlocks)
{
    const char* file =
        "Intro line\r\n"
        ";;SAVE_BLOCK ID=\"A\" TIMELINE=\"t\" PARENT=\"\";;\r\n"
        "from A\r\n"
        ";;END_SAVE_DATA;;\r\n"
        ";;SAVE_BLOCK ID=\"B\" TIMELINE=\"t\" PARENT=\"A\";;\n"
        "from B\n"
        ";;END_SAVE_DATA;;\n"
        "Outro\n";
    CHECK_EQ(Assemble(file, { "A" }), std::string("Intro line\nfrom A\nOutro\n"));
    CHECK_EQ(Assemble(file, { "A", "B" }), std::string("Intro line\nfrom A\nfrom B\nOutro\n"));
    CHECK_EQ(Assemble(file, {}), std::string("Intro line\nOutro\n"));
}

TEST(OldBooks_Bookmarks)
{
    const auto m = TakeBookmarks("First\r\n[bookmark1]\r\nSecond\n  [bookmark12] \nThird\n[bookmarkX]\n");
    CHECK_EQ(m.text, std::string("First\nSecond\nThird\n[bookmarkX]\n"));
    CHECK_EQ(m.marks.size(), std::size_t{ 2 });
    CHECK_EQ(m.marks[0].first, std::size_t{ 6 });  // the start of "Second"
    CHECK_EQ(m.marks[0].second, 1u);
    CHECK_EQ(m.marks[1].first, std::size_t{ 13 });
    CHECK_EQ(m.marks[1].second, 12u);
}
