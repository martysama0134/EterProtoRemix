#include <doctest/doctest.h>

#include "TextDoc.h"

#include <eterproto/Tsv.h>

#include <span>
#include <string>
#include <vector>

using eterproto::app::Render;
using eterproto::app::RecordPatch;
using eterproto::app::TextDoc;

namespace {

const std::vector<std::string> kTexts = {
    "VNUM\tNAME\r\n101\tWolf\r\n102\tBear\r\n",
    "VNUM\tNAME\n101\tWolf\n102\tBear\n",
    "VNUM\tNAME\r\n101\tWolf\n102\tBear\r\n",
    "VNUM\tNAME\r\n101\tWolf\r\n102\tBear",
    "# comment\r\nVNUM\tNAME\r\n#101\tskipped\r\n101\tWolf\r\n",
    "VNUM\tNAME\r\n\r\n   \r\n101\tWolf\r\n\t\r\n",
    "VNUM\tNAME\r\n101\t\"two\r\nlines\"\r\n102\tBear\r\n",
    "VNUM\tNAME\r\n\t101\tWolf\r\n",
    "VNUM\tNAME\r\n101\t\"open\r\n\r\n# inside\r\nclose\"\textra\r\n",
    "VNUM\tNAME\r\n101\t\"never closed\r\n102\tBear",
    "VNUM\tNAME\xB0\xA1\r\n101\t\xB4\xC1\xB4\xEB\r\n",
    "",
};

std::string RenderOne(const TextDoc& doc, RecordPatch patch)
{
    return Render(doc, std::span(&patch, 1), {});
}

}

TEST_CASE("Records match the kit tokenizer")
{
    for (const auto& text : kTexts)
    {
        CAPTURE(text);
        CHECK(TextDoc(text).RecordCount() == eterproto::TsvTable::Parse(text).RowCount());
    }
    const TextDoc doc(kTexts[6]);
    CHECK(doc.RecordAt(1).lineCount == 2);
    CHECK(doc.RecordAt(1).quoted);
    CHECK_FALSE(doc.RecordAt(2).quoted);
    CHECK(doc.RecordText(1) == "101\t\"two\r\nlines\"");
    CHECK(doc.RecordAt(2).firstLine == 3);
}

TEST_CASE("Rendering without patches returns the input bytes")
{
    for (const auto& text : kTexts)
    {
        CAPTURE(text);
        const TextDoc doc(text);
        CHECK(Render(doc, {}, {}) == text);
        CHECK(doc.Bytes() == text);
    }
}

TEST_CASE("The dominant line ending wins, CRLF on a tie")
{
    CHECK(TextDoc("a\nb\nc\r\n").Newline() == "\n");
    CHECK(TextDoc("a\r\nb\n").Newline() == "\r\n");
    CHECK(TextDoc("").Newline() == "\r\n");
}

TEST_CASE("A cell patch changes only that cell")
{
    const std::string in = "VNUM\tEXP\tDEF\r\n101\t 15\t4\n102\t582\t29";
    const TextDoc doc(in);
    CHECK(RenderOne(doc, { 1, { { 1, "20" } } }) == "VNUM\tEXP\tDEF\r\n101\t20\t4\n102\t582\t29");
    CHECK(RenderOne(doc, { 2, { { 0, "103" }, { 2, "30" } } }) == "VNUM\tEXP\tDEF\r\n101\t 15\t4\n103\t582\t30");
}

TEST_CASE("Patching a missing trailing cell pads with tabs")
{
    const TextDoc doc("VNUM\tA\tB\tC\r\n101\t15\r\n");
    CHECK(RenderOne(doc, { 1, { { 3, "X" } } }) == "VNUM\tA\tB\tC\r\n101\t15\t\tX\r\n");
}

TEST_CASE("Leading tabs shift kit indexes")
{
    const TextDoc doc("VNUM\tEXP\r\n\t101\t15\r\n");
    CHECK(RenderOne(doc, { 1, { { 1, "20" } } }) == "VNUM\tEXP\r\n\t101\t20\r\n");
    const TextDoc spaced("VNUM\tEXP\r\n \t 101\t15\r\n");
    CHECK(RenderOne(spaced, { 1, { { 0, "102" } } }) == "VNUM\tEXP\r\n \t102\t15\r\n");
}

TEST_CASE("Whole, remove and append")
{
    const TextDoc doc(kTexts[6]);
    RecordPatch whole{ 1 };
    whole.whole = "101\tone";
    CHECK(Render(doc, std::span(&whole, 1), {}) == "VNUM\tNAME\r\n101\tone\r\n102\tBear\r\n");

    RecordPatch remove{ 1 };
    remove.remove = true;
    CHECK(Render(doc, std::span(&remove, 1), {}) == "VNUM\tNAME\r\n102\tBear\r\n");

    const std::vector<std::string> appended = { "103\tFox", "104\tCat" };
    CHECK(Render(TextDoc("V\n1\n2\r\n"), {}, appended) == "V\n1\n2\r\n103\tFox\n104\tCat\n");
    CHECK(Render(TextDoc("V\r\n1"), {}, appended) == "V\r\n1\r\n103\tFox\r\n104\tCat");
    CHECK(Render(TextDoc(""), {}, appended) == "103\tFox\r\n104\tCat\r\n");

    RecordPatch removeLast{ 2 };
    removeLast.remove = true;
    CHECK(Render(TextDoc("V\r\n1\r\n2"), std::span(&removeLast, 1), {}) == "V\r\n1");

    std::vector<RecordPatch> two(2);
    two[0].record = 2;
    two[0].cells = { { 1, "B" } };
    two[1].record = 1;
    two[1].cells = { { 1, "A" } };
    CHECK(Render(TextDoc("V\tN\r\n1\tx\r\n2\ty\r\n"), two, {}) == "V\tN\r\n1\tA\r\n2\tB\r\n");
}

TEST_CASE("Records sort by the number at the start of their key cell; lines before a record move with it")
{
    using eterproto::app::SortRecordsByKey;
    const TextDoc doc("VNUM\tNAME\r\n102\tBear\r\n# wolves\r\n101\tWolf\r\n20~30\tRange\r\n");
    const auto sorted = SortRecordsByKey(doc, 0);
    REQUIRE(sorted);
    CHECK(sorted->text == "VNUM\tNAME\r\n20~30\tRange\r\n# wolves\r\n101\tWolf\r\n102\tBear\r\n");
    // Old record index -> new: the header stays first.
    CHECK(sorted->newIndexOf == std::vector<std::size_t>{ 0, 3, 2, 1 });

    // Already in order, or a key that is not a number: nothing to do.
    CHECK_FALSE(SortRecordsByKey(TextDoc("VNUM\tNAME\r\n101\tWolf\r\n101\tWolf 2\r\n102\tBear\r\n"), 0));
    CHECK_FALSE(SortRecordsByKey(TextDoc("VNUM\tNAME\r\n102\tBear\r\nabc\tWolf\r\n101\tDog\r\n"), 0));

    // The key cell may be another one; equal keys keep their order; a file without a final newline keeps none.
    const auto second = SortRecordsByKey(TextDoc("A\tVNUM\nx\t5\ny\t3\nz\t3"), 1);
    REQUIRE(second);
    CHECK(second->text == "A\tVNUM\ny\t3\nz\t3\nx\t5");
}
