#include "Test.h"

#include "core/FillIn.h"

using namespace core;

namespace
{
    // the answer "LET THEM": blanks at 0..2 and 4..7
    constexpr std::u16string_view kAnswer = u"LETTHEM";

    FillIn Puzzle() { return FillIn::FromBlanks(u"___ ____", 0, 8); }

    std::u16string Shown(const FillIn& a_fill)
    {
        RichText doc = RichText::Plain(u"___ ____");
        a_fill.Render(doc, {}, {}, {}, false);
        return doc.text;
    }

    void TypeAll(FillIn& a_fill, std::u16string_view a_letters)
    {
        for (const char16_t c : a_letters) {
            a_fill.Type(c);
        }
    }

    // what the Transcription Framework does on Enter: judge everything typed; one letter = a probe
    void Enter(FillIn& a_fill)
    {
        const auto typed = a_fill.Typed();
        std::vector<bool> right;
        for (const auto& g : typed) {
            right.push_back(kAnswer[g.slot] == g.letter);
        }
        a_fill.Judge(right);
        if (typed.size() == 1) {
            std::vector<FillGuess> hints;
            for (std::size_t i = 0; i < kAnswer.size(); ++i) {
                if (kAnswer[i] == typed[0].letter) {
                    hints.push_back({ i, typed[0].letter });
                }
            }
            a_fill.ShowHints(std::move(hints));
        }
    }
}

TEST(FillIn_ProbeShowsWhereTheLetterIs)
{
    auto fill = Puzzle();
    fill.Type(u'E');  // one letter, wrong for the first blank
    Enter(fill);
    CHECK(fill.Slots()[0].state == SlotState::kEmpty);  // nothing remains of it
    CHECK_EQ(fill.Cursor(), std::size_t(0));
    CHECK_EQ(Shown(fill), std::u16string(u"_E_ __E_"));  // hints where E is
    fill.Type(u'L');                                       // typing again clears the hints
    CHECK_EQ(Shown(fill), std::u16string(u"L__ ____"));
    Enter(fill);  // right: stays in ink, the probe hints show the other L's (none)
    CHECK(fill.Slots()[0].state == SlotState::kSolved);
    CHECK_EQ(fill.Cursor(), std::size_t(1));
}

TEST(FillIn_WritingWholeWordsOneAttemptNoHints)
{
    auto fill = Puzzle();
    TypeAll(fill, u"LETTHAM");  // the whole line, one mistake
    CHECK(fill.PastEnd());
    Enter(fill);
    CHECK_EQ(Shown(fill), std::u16string(u"LET TH_M"));  // wrong letter vanished, no hints
    CHECK_EQ(fill.Cursor(), std::size_t(5));               // the first unsolved blank
    fill.Type(u'E');
    Enter(fill);
    CHECK(fill.Complete());
    CHECK(!fill.Type(u'Z'));  // Enter now means "done"
}

TEST(FillIn_ExtraLettersIgnoredAndBackspace)
{
    auto fill = Puzzle();
    std::size_t accepted = 0;
    for (const char16_t c : std::u16string(u"ABCDEFGHIJKLMNOP")) {
        accepted += fill.Type(c) ? 1 : 0;
    }
    CHECK_EQ(accepted, std::size_t(7));
    CHECK_EQ(Shown(fill), std::u16string(u"ABC DEFG"));
    fill.Backspace();  // from past the end: the last letter
    fill.Backspace();
    CHECK_EQ(Shown(fill), std::u16string(u"ABC DE__"));
    fill.Home();
    fill.Delete();
    CHECK_EQ(Shown(fill), std::u16string(u"_BC DE__"));
}

TEST(FillIn_GivenLettersAreSkipped)
{
    auto fill = Puzzle();
    fill.Reveal(2, u'T');  // mastered letters, given
    fill.Reveal(3, u'T');
    TypeAll(fill, u"LEHEM");  // typing skips the given T's
    CHECK_EQ(Shown(fill), std::u16string(u"LET THEM"));
    Enter(fill);
    CHECK(fill.Complete());
}

TEST(FillIn_KeptHintsStay)
{
    const std::u16string text = u"_ _ _";
    auto                 fill = core::FillIn::FromBlanks(text, 0, text.size());
    fill.KeepHints({ { 0, u'A' }, { 2, u'A' } });
    fill.ShowHints({ { 1, u'B' } });
    core::RichText doc;
    doc.text = text;
    doc.attrs.assign(text.size(), 0);
    core::CharStyle solved, cursor, hint;
    hint.color = 0x123456;
    fill.Render(doc, solved, cursor, hint, false);
    CHECK(doc.text == std::u16string(u"A B A"));
    // typing clears the temporary hint, not the kept ones; the typed letter shows over a kept hint
    fill.Type(u'X');
    fill.Render(doc, solved, cursor, hint, false);
    CHECK(doc.text == std::u16string(u"X _ A"));
    // a solved slot no longer shows its hint
    fill.Judge({ false });
    fill.Reveal(2, u'A');
    fill.Render(doc, solved, cursor, hint, false);
    CHECK(doc.text == std::u16string(u"A _ A"));
    CHECK(doc.attrs[4] != doc.attrs[0]);  // solved style, not the hint style
}
