#include <doctest/doctest.h>

#include "EditFixtures.h"
#include "Config.h"
#include "Countries.h"
#include "TextSource.h"

#include <eterproto/File.h>
#include <eterproto/Tsv.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <random>
#include <string>
#include <thread>

using eterproto::Value;
using eterproto::app::ChangedOnDiskError;
using eterproto::app::SaveOptions;
using eterproto::app::TextSource;
using namespace editfixtures;

namespace {

class TempDir
{
public:
    TempDir()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("eterproto_src_" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() { std::filesystem::remove_all(path_); }
    const std::filesystem::path& Path() const { return path_; }

private:
    std::filesystem::path path_;
};

constexpr std::string_view kMobText =
    "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\n"
    "# boss list below\n"
    "102\tWolf\tS_PAWN\tMEDIUM\tAGGR,COWARD\t1.4\n"
    "101\tDog\tPAWN\t\t\t1.0\textra\n";
constexpr std::string_view kMobNames = "VNUM\tLOCALE_NAME\r\n102\tWolf EN\r\n999\tOrphan\r\n101\tDog EN\r\n";

const eterproto::Proto& Mob()
{
    return Fixture().GetProto("mob");
}

void Seed(const TempDir& dir, std::string_view mob = kMobText, std::string_view names = kMobNames)
{
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", mob);
    if (!names.empty())
        eterproto::WriteFile(dir.Path() / "mob_names.txt", names);
}

Value Real(float real)
{
    Value value;
    value.real = real;
    return value;
}

Value Number(std::int64_t number)
{
    Value value;
    value.number = number;
    return value;
}

Value Text(std::string text)
{
    Value value;
    value.text = std::move(text);
    return value;
}

std::string Replace(std::string text, std::string_view from, std::string_view to)
{
    const auto at = text.find(from);
    REQUIRE(at != std::string::npos);
    text.replace(at, from.size(), to);
    return text;
}

bool HasIssue(const TextSource& source, std::string_view message, std::string_view token)
{
    for (const auto& issue : source.Issues())
        if (issue.message == message && issue.token == token)
            return true;
    return false;
}

}

TEST_CASE("Open then render without edits returns the files' bytes")
{
    const TempDir dir;
    Seed(dir);
    const auto source = TextSource::Open(Mob(), dir.Path());
    CHECK(source.Table().Size() == 2);
    CHECK(source.Table().At(0)[Col(Mob(), "locale_name")].text == "Wolf EN");
    CHECK(source.RenderProto() == kMobText);
    CHECK(source.RenderNames() == kMobNames);
}

TEST_CASE("One edit changes one cell")
{
    const TempDir dir;
    Seed(dir);
    auto source = TextSource::Open(Mob(), dir.Path());
    source.Table().Set(0, Col(Mob(), "DAM_MULTIPLY"), Real(2.5f));
    CHECK(source.RenderProto() == Replace(std::string(kMobText), "\t1.4\n", "\t2.5\n"));
    source.Table().Set(1, Col(Mob(), "DAM_MULTIPLY"), Real(3.0f));
    CHECK(source.RenderProto().ends_with("101\tDog\tPAWN\t\t\t3.0\textra\n"));
    CHECK(source.RenderNames() == kMobNames);
}

TEST_CASE("Unknown flags round-trip and survive edits")
{
    const TempDir dir;
    Seed(dir, Replace(std::string(kMobText), "AGGR,COWARD", "AGGR,FALL"));
    auto source = TextSource::Open(Mob(), dir.Path());
    CHECK(HasIssue(source, "unknown flag", "FALL"));
    const auto ai = Col(Mob(), "AI_FLAG");
    source.Table().Set(0, ai, Number(Flag(Mob(), ai, "AGGR") | Flag(Mob(), ai, "COWARD")));
    CHECK(source.RenderProto().find("\tAGGR,COWARD,FALL\t1.4\n") != std::string::npos);
}

TEST_CASE("Quoted rows are rewritten whole and keep unknown tokens")
{
    const TempDir dir;
    Seed(dir, Replace(Replace(std::string(kMobText), "102\tWolf\tS_PAWN", "102\t\"Wo\"\"lf\"\tELITE"), "AGGR,COWARD", "AGGR,FALL"));
    auto source = TextSource::Open(Mob(), dir.Path());
    CHECK(source.Table().At(0)[Col(Mob(), "NAME")].text == "Wo\"lf");
    source.Table().Set(0, Col(Mob(), "DAM_MULTIPLY"), Real(2.5f));
    CHECK(source.RenderProto().find("102\t\"Wo\"\"lf\"\tELITE\tMEDIUM\tAGGR,FALL\t2.5\n") != std::string::npos);
}

TEST_CASE("An unknown enum token stays when other cells change")
{
    const TempDir dir;
    Seed(dir, Replace(std::string(kMobText), "S_PAWN", "ELITE"));
    auto source = TextSource::Open(Mob(), dir.Path());
    CHECK(HasIssue(source, "unknown token", "ELITE"));
    source.Table().Set(0, Col(Mob(), "DAM_MULTIPLY"), Real(2.5f));
    CHECK(source.RenderProto().find("102\tWolf\tELITE\tMEDIUM\tAGGR,COWARD\t2.5\n") != std::string::npos);
}

TEST_CASE("UnknownTokens lists what the schema doesn't define")
{
    using eterproto::app::Unknown;
    using eterproto::app::UnknownTokens;
    const auto row = Mob().MakeRow();
    const auto& rank = Mob().columns[Col(Mob(), "RANK")];
    const auto& ai = Mob().columns[Col(Mob(), "AI_FLAG")];
    CHECK(UnknownTokens(rank, row, " ELITE ") == Unknown{ "ELITE" });
    CHECK(UnknownTokens(rank, row, "S_PAWN").empty());
    CHECK(UnknownTokens(ai, row, "AGGR,FALL,JUMP") == Unknown{ "FALL", "JUMP" });
    CHECK(UnknownTokens(ai, row, "AGGR").empty());
    CHECK(UnknownTokens(Mob().columns[Col(Mob(), "DAM_MULTIPLY")], row, "abc").empty());
}

TEST_CASE("Duplicate vnums stay separate rows")
{
    const TempDir dir;
    Seed(dir, Replace(std::string(kMobText), "102\tWolf", "101\tWolf"));
    auto source = TextSource::Open(Mob(), dir.Path());
    REQUIRE(source.Table().Size() == 2);
    source.Table().Set(1, Col(Mob(), "DAM_MULTIPLY"), Real(3.0f));
    const auto proto = source.RenderProto();
    CHECK(proto.find("101\tWolf\tS_PAWN\tMEDIUM\tAGGR,COWARD\t1.4\n") != std::string::npos);
    CHECK(proto.find("101\tDog\tPAWN\t\t\t3.0\textra\n") != std::string::npos);
    source.Table().Set(1, Col(Mob(), "locale_name"), Text("Hund"));
    CHECK(source.RenderNames() == Replace(std::string(kMobNames), "101\tDog EN", "101\tHund"));
}

TEST_CASE("Text edits with tab or quote are quoted and read back")
{
    const TempDir dir;
    Seed(dir);
    auto source = TextSource::Open(Mob(), dir.Path());
    source.Table().Set(0, Col(Mob(), "NAME"), Text("a\"b\tc"));
    const auto rendered = source.RenderProto();
    const auto table = eterproto::TsvTable::Parse(rendered);
    REQUIRE(table.RowCount() == 3);
    CHECK(table.Row(1)[1] == "a\"b\tc");
    CHECK(table.Row(1)[5] == "1.4");
}

TEST_CASE("Names: orphans kept, new vnum appended, missing file created")
{
    const TempDir dir;
    Seed(dir);
    auto source = TextSource::Open(Mob(), dir.Path());
    const auto copy = source.Table().Duplicate(0);
    source.Table().Set(copy, Col(Mob(), "VNUM"), Number(555));
    source.Table().Set(copy, Col(Mob(), "locale_name"), Text("New"));
    CHECK(source.RenderNames() == std::string(kMobNames) + "555\tNew\r\n");

    const TempDir bare;
    Seed(bare, kMobText, {});
    auto noNames = TextSource::Open(Mob(), bare.Path());
    CHECK(noNames.RenderNames().empty());
    CHECK(noNames.Table().At(0)[Col(Mob(), "locale_name")].text == "Wolf");
    noNames.Table().Set(0, Col(Mob(), "locale_name"), Text("Wolf EN"));
    CHECK(noNames.RenderNames() == "VNUM\tLOCALE_NAME\n102\tWolf EN\n");
}

TEST_CASE("Clearing a fallback name writes an explicit empty line")
{
    const TempDir dir;
    Seed(dir, kMobText, "VNUM\tLOCALE_NAME\r\n102\tWolf EN\r\n");
    auto source = TextSource::Open(Mob(), dir.Path());
    REQUIRE(source.Table().At(1)[Col(Mob(), "locale_name")].text == "Dog"); // fallback: the NAME column
    source.Table().Set(1, Col(Mob(), "locale_name"), Text(""));
    CHECK(source.RenderNames() == "VNUM\tLOCALE_NAME\r\n102\tWolf EN\r\n101\t\r\n");
    source.Save(SaveOptions{ false });

    // The save put both files in vnum order: 101 is the first row now.
    auto reopened = TextSource::Open(Mob(), dir.Path());
    CHECK(reopened.Table().At(0)[Col(Mob(), "locale_name")].text.empty());
    // Naming it again rewrites the vnum-only line.
    reopened.Table().Set(0, Col(Mob(), "locale_name"), Text("Dog EN"));
    CHECK(reopened.RenderNames() == "VNUM\tLOCALE_NAME\r\n101\tDog EN\r\n102\tWolf EN\r\n");
}

TEST_CASE("An added row with an empty name writes no names line")
{
    const TempDir dir;
    Seed(dir);
    auto source = TextSource::Open(Mob(), dir.Path());
    const auto copy = source.Table().Duplicate(0);
    source.Table().Set(copy, Col(Mob(), "VNUM"), Number(555));
    source.Table().Set(copy, Col(Mob(), "locale_name"), Text(""));
    CHECK(source.RenderNames() == kMobNames);
}

TEST_CASE("Added and deleted rows")
{
    const TempDir dir;
    Seed(dir);
    auto source = TextSource::Open(Mob(), dir.Path());
    source.Table().Duplicate(0);
    source.Table().Delete(1);
    CHECK(source.RenderProto() ==
          "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\n"
          "# boss list below\n"
          "102\tWolf\tS_PAWN\tMEDIUM\tAGGR,COWARD\t1.4\n"
          "102\tWolf\tS_PAWN\tMEDIUM\tAGGR,COWARD\t1.4\n");
    CHECK(source.RenderNames() == kMobNames);
}

TEST_CASE("A row with a bad key stays in the file untouched")
{
    const TempDir dir;
    Seed(dir, Replace(std::string(kMobText), "101\tDog", "abc\tDog"));
    auto source = TextSource::Open(Mob(), dir.Path());
    CHECK(source.Table().Size() == 1);
    CHECK(HasIssue(source, "row skipped: invalid vnum", ""));
    source.Table().Set(0, Col(Mob(), "DAM_MULTIPLY"), Real(2.5f));
    CHECK(source.RenderProto().ends_with("abc\tDog\tPAWN\t\t\t1.0\textra\n"));
}

TEST_CASE("Issues map to table rows")
{
    const TempDir dir;
    Seed(dir, Replace(std::string(kMobText), "\tPAWN\t", "\tPAWNN\t"));
    const auto source = TextSource::Open(Mob(), dir.Path());
    REQUIRE_FALSE(source.Issues().empty());
    const auto& issue = source.Issues().back();
    CHECK(issue.token == "PAWNN");
    CHECK(issue.row == 3);
    CHECK(source.IssueRow(issue) == 1);
    // The comment above the rows counts as a line but not as a record.
    CHECK(source.IssueLine(issue) == 4);
}

TEST_CASE("Save writes backup and refuses a file changed on disk")
{
    const TempDir dir;
    Seed(dir);
    auto source = TextSource::Open(Mob(), dir.Path());
    source.Table().Set(0, Col(Mob(), "DAM_MULTIPLY"), Real(2.5f));
    source.Table().Duplicate(1);
    const auto result = source.Save({});
    // The names file was out of vnum order, so it is written too.
    REQUIRE(result.written.size() == 2);
    REQUIRE(result.backups.size() == 2);
    CHECK(eterproto::ReadFile(result.backups[0]) == std::string(kMobText));
    const auto saved = eterproto::ReadFile(dir.Path() / "mob_proto.txt");
    CHECK(saved == source.RenderProto());
    // In vnum order, the duplicate in its place; the comment moved with the record under it, every line kept as written.
    CHECK(saved ==
          "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\n"
          "101\tDog\tPAWN\t\t\t1.0\textra\n"
          "101\tDog\tPAWN\t\t\t1.0\n"
          "# boss list below\n"
          "102\tWolf\tS_PAWN\tMEDIUM\tAGGR,COWARD\t2.5\n");
    CHECK(eterproto::ReadFile(dir.Path() / "mob_names.txt") == "VNUM\tLOCALE_NAME\r\n101\tDog EN\r\n102\tWolf EN\r\n999\tOrphan\r\n");
    CHECK(source.Table().DirtyCount() == 0);
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "mob_proto.txt.tmp"));

    // After a save, rows map to the new file's records (the sorted ones).
    source.Table().Set(2, Col(Mob(), "DAM_MULTIPLY"), Real(4.0f));
    const std::string edited =
        "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\n"
        "101\tDog\tPAWN\t\t\t1.0\textra\n"
        "101\tDog\tPAWN\t\t\t4.0\n"
        "# boss list below\n"
        "102\tWolf\tS_PAWN\tMEDIUM\tAGGR,COWARD\t2.5\n";
    CHECK(source.RenderProto() == edited);

    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", *saved + "103\tCat\tPAWN\t\t\t1.0\n");
    CHECK_THROWS_AS(source.Save({}), ChangedOnDiskError);
    SaveOptions force;
    force.force = true;
    force.backup = false;
    const auto forced = source.Save(force);
    CHECK(forced.backups.empty());
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") == edited);
}

TEST_CASE("Save normalized rewrites the whole file")
{
    const TempDir dir;
    Seed(dir);
    auto source = TextSource::Open(Mob(), dir.Path());
    SaveOptions options;
    options.normalized = true;
    options.backup = false;
    source.Save(options);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") ==
          "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n"
          "101\tDog\tPAWN\t\t\t1.0\r\n"
          "102\tWolf\tS_PAWN\tMEDIUM\tAGGR,COWARD\t1.4\r\n");
    CHECK(eterproto::ReadFile(dir.Path() / "mob_names.txt") == "VNUM\tLOCALE_NAME\r\n101\tDog EN\r\n102\tWolf EN\r\n999\tOrphan\r\n");
}

TEST_CASE("Golden files round-trip byte for byte")
{
    char* golden = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&golden, &length, "ETERPROTO_GOLDEN_DIR") != 0 || !golden)
    {
        MESSAGE("skipped: ETERPROTO_GOLDEN_DIR is not set");
        return;
    }
    const std::filesystem::path dir(eterproto::app::PathFromUtf8(golden));
    std::free(golden);
    for (const auto* name : { "item", "mob" })
    {
        CAPTURE(name);
        const auto& proto = Reference().GetProto(name);
        const auto source = TextSource::Open(proto, dir);
        CHECK(source.Table().Size() > 1000);
        CHECK(source.RenderProto() == eterproto::ReadFile(dir / proto.txtFile));
        CHECK(source.RenderNames() == eterproto::ReadFile(dir / proto.namesFile));
    }
}

TEST_CASE("Changing a parent type rewrites the subtype cell it decides")
{
    const TempDir dir;
    constexpr std::string_view header =
        "ITEM_VNUM~RANGE\tITEM_NAME(K)\tITEM_TYPE\tSUB_TYPE\tSIZE\tANTI_FLAG\tGOLD\tLIMIT_TYPE0\tLIMIT_VALUE0\tVALUE0\tVALUE1\tATTU_ADDON\r\n";
    eterproto::WriteFile(dir.Path() / "item_proto.txt", std::string(header) + "300\tKnife\tITEM_WEAPON\tWEAPON_DAGGER\t2\tNONE\t500\tLEVEL\t30\t1\t2\t0\r\n");
    const auto& item = Fixture().GetProto("item");
    auto source = TextSource::Open(item, dir.Path());
    source.Table().Set(0, Col(item, "ITEM_TYPE"), Number(Token(item, Col(item, "ITEM_TYPE"), "ITEM_DS")));
    const auto shown = source.Table().FormatCell(0, Col(item, "SUB_TYPE"));
    CHECK(source.RenderProto().find("\tITEM_DS\t" + shown + "\t2\t") != std::string::npos);
}

TEST_CASE("Renumbering a saved row keeps its locale name")
{
    const TempDir dir;
    Seed(dir);
    auto source = TextSource::Open(Mob(), dir.Path());
    source.Table().Set(0, Col(Mob(), "VNUM"), Number(999102));
    CHECK(source.RenderNames() == std::string(kMobNames) + "999102\tWolf EN\r\n");
}

TEST_CASE("A whole-record rewrite keeps extra columns and untouched cells as written")
{
    const TempDir dir;
    Seed(dir, Replace(Replace(std::string(kMobText), "102\tWolf\tS_PAWN", "102\t\"Wo\"\"lf\"\tS_PAWN"), "\t1.4\n", "\t1.4\textra\n"));
    auto source = TextSource::Open(Mob(), dir.Path());
    source.Table().Set(0, Col(Mob(), "DAM_MULTIPLY"), Real(2.5f));
    CHECK(source.RenderProto().find("102\t\"Wo\"\"lf\"\tS_PAWN\tMEDIUM\tAGGR,COWARD\t2.5\textra\n") != std::string::npos);

    const TempDir quote;
    Seed(quote, Replace(std::string(kMobText), "\t1.0\textra\n", "\t1.0x\textra\n"));
    auto odd = TextSource::Open(Mob(), quote.Path());
    odd.Table().Set(1, Col(Mob(), "NAME"), Text("D\"og"));
    CHECK(odd.RenderProto().ends_with("101\t\"D\"\"og\"\tPAWN\t\t\t1.0x\textra\n"));
}

TEST_CASE("A save that fails before replacing anything leaves both files untouched")
{
    const TempDir dir;
    Seed(dir);
    auto source = TextSource::Open(Mob(), dir.Path());
    source.Table().Set(0, Col(Mob(), "DAM_MULTIPLY"), Real(2.5f));
    source.Table().Set(0, Col(Mob(), "locale_name"), Text("Wolf DE"));
    std::filesystem::create_directories(dir.Path() / "mob_names.txt.tmp");   // the names temp file can't be written
    SaveOptions options;
    options.backup = false;
    CHECK_THROWS(source.Save(options));
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") == std::string(kMobText));
    CHECK(eterproto::ReadFile(dir.Path() / "mob_names.txt") == std::string(kMobNames));
    CHECK(source.Table().DirtyCount() == 2);
}

namespace {

std::size_t CountBackups(const TempDir& dir, const std::string& file)
{
    std::size_t count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir.Path()))
        count += eterproto::PathToUtf8(entry.path().filename()).starts_with(file + ".bak-") ? 1 : 0;
    return count;
}

void SetReadOnly(const std::filesystem::path& file, bool readOnly)
{
    if (readOnly)
        std::filesystem::permissions(file, std::filesystem::perms::all, std::filesystem::perm_options::remove); // = read-only on Windows
    else
        std::filesystem::permissions(file, std::filesystem::perms::owner_write, std::filesystem::perm_options::add);
}

}

TEST_CASE("A save that cannot replace the file leaves no backup of it")
{
    const TempDir dir;
    Seed(dir);
    auto source = TextSource::Open(Mob(), dir.Path());
    source.Table().Set(0, Col(Mob(), "DAM_MULTIPLY"), Real(2.5f));
    SetReadOnly(dir.Path() / "mob_proto.txt", true);
    CHECK_THROWS_WITH(source.Save({}), doctest::Contains("nothing was saved"));
    SetReadOnly(dir.Path() / "mob_proto.txt", false);
    CHECK(CountBackups(dir, "mob_proto.txt") == 0);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") == std::string(kMobText));
}

TEST_CASE("A save that stops halfway keeps the backup of the file it replaced only")
{
    const TempDir dir;
    Seed(dir);
    auto source = TextSource::Open(Mob(), dir.Path());
    source.Table().Set(0, Col(Mob(), "DAM_MULTIPLY"), Real(2.5f));
    source.Table().Set(0, Col(Mob(), "locale_name"), Text("Wolf DE"));
    SetReadOnly(dir.Path() / "mob_names.txt", true);
    CHECK_THROWS_WITH(source.Save({}), doctest::Contains("mob_proto.txt was already saved"));
    SetReadOnly(dir.Path() / "mob_names.txt", false);
    CHECK(CountBackups(dir, "mob_proto.txt") == 1);
    CHECK(CountBackups(dir, "mob_names.txt") == 0);
}

TEST_CASE("A row whose vnum does not fit a dword is skipped when opened")
{
    const TempDir dir;
    Seed(dir, "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\n-5\tBad\tPAWN\t\t\t1.0\n101\tDog\tPAWN\t\t\t1.0\n");
    auto source = TextSource::Open(Mob(), dir.Path());
    REQUIRE(source.Table().Size() == 1);
    CHECK(source.Table().At(0)[Col(Mob(), "VNUM")].number == 101);
    REQUIRE_FALSE(source.Issues().empty());
    CHECK(source.Issues().back().message == "row skipped: invalid vnum");
}

namespace {

// Rows: 0 = 102 (Wolf), 1 = 101 (Dog). Root names from kMobNames; de names 102, it names 101.
TextSource OpenCountries(const TempDir& dir)
{
    Seed(dir);
    std::filesystem::create_directories(dir.Path() / "de");
    std::filesystem::create_directories(dir.Path() / "it");
    REQUIRE(eterproto::WriteFile(dir.Path() / "de" / "mob_names.txt", "VNUM\tLOCALE_NAME\r\n102\tWolf DE\r\n"));
    REQUIRE(eterproto::WriteFile(dir.Path() / "it" / "mob_names.txt", "VNUM\tLOCALE_NAME\r\n101\tCane\r\n"));
    return TextSource::OpenCountries(Mob(), dir.Path(), { "de", "it" });
}

Value Named(std::string text)
{
    Value value;
    value.text = std::move(text);
    value.extra = 1;
    return value;
}

}

TEST_CASE("Country names load as extra columns: explicit names and fallbacks")
{
    const TempDir dir;
    auto source = OpenCountries(dir);
    const auto de = source.CountryColumn(0);
    const auto it = source.CountryColumn(1);
    CHECK(de == Mob().columns.size());
    CHECK(source.Table().ColumnCount() == Mob().columns.size() + 2);
    CHECK(source.Table().At(0)[de].text == "Wolf DE");
    CHECK(source.Table().At(0)[de].extra == 1);
    CHECK(source.Table().At(1)[de].extra == 0);
    CHECK(source.Fallback(1, 0) == std::pair<std::string, eterproto::app::NameFrom>{ "Dog EN", eterproto::app::NameFrom::Root });
    CHECK(source.Table().At(1)[it].text == "Cane");
}

TEST_CASE("Showing a fallback is not an edit")
{
    const TempDir dir;
    auto source = OpenCountries(dir);
    CHECK(source.Table().DirtyCount() == 0);
    // Only the proto and root names files, which were out of vnum order; no country file.
    const auto saved = source.Save(SaveOptions{ false });
    CHECK(saved.written == std::vector<std::filesystem::path>{ dir.Path() / "mob_proto.txt", dir.Path() / "mob_names.txt" });
    CHECK(source.Save(SaveOptions{ false }).written.empty());
}

TEST_CASE("Undo addresses the country column it was made in")
{
    const TempDir dir;
    auto source = OpenCountries(dir);
    const auto de = source.CountryColumn(0);
    const auto it = source.CountryColumn(1);
    source.Table().Set(0, de, Named("Wolf DE2"));
    source.Table().Set(0, it, Named("Lupo"));
    REQUIRE(source.Table().Undo());
    CHECK(source.Table().At(0)[it].extra == 0);
    CHECK(source.Table().At(0)[de].text == "Wolf DE2");
    REQUIRE(source.Table().Undo());
    CHECK(source.Table().At(0)[de].text == "Wolf DE");
}

TEST_CASE("A root name edit refreshes country fallbacks")
{
    const TempDir dir;
    auto source = OpenCountries(dir);
    source.Table().Set(1, Col(Mob(), "locale_name"), Text("Doggy"));
    CHECK(source.Fallback(1, 0).first == "Doggy");
}

TEST_CASE("A NAME edit refreshes fallbacks of vnums without a root name")
{
    const TempDir dir;
    Seed(dir, kMobText, "VNUM\tLOCALE_NAME\r\n102\tWolf EN\r\n");
    auto source = TextSource::OpenCountries(Mob(), dir.Path(), { "de" });
    REQUIRE(source.Fallback(1, 0) == std::pair<std::string, eterproto::app::NameFrom>{ "Dog", eterproto::app::NameFrom::Korean });
    source.Table().Set(1, Col(Mob(), "NAME"), Text("Doggo"));
    CHECK(source.Fallback(1, 0) == std::pair<std::string, eterproto::app::NameFrom>{ "Doggo", eterproto::app::NameFrom::Korean });
}

TEST_CASE("Explicit empty names and Use fallback render as lines and removals")
{
    const TempDir dir;
    auto source = OpenCountries(dir);
    const auto de = source.CountryColumn(0);
    source.Table().Set(1, de, Named(""));
    CHECK(source.RenderCountry(0) == "VNUM\tLOCALE_NAME\r\n102\tWolf DE\r\n101\t\r\n");
    source.ClearName(0, de);
    CHECK(source.Table().At(0)[de].extra == 0);
    CHECK(source.RenderCountry(0) == "VNUM\tLOCALE_NAME\r\n101\t\r\n");
    REQUIRE(source.Table().Undo());
    REQUIRE(source.Table().Undo());
    CHECK(source.RenderCountry(0) == "VNUM\tLOCALE_NAME\r\n102\tWolf DE\r\n");
}

TEST_CASE("Saving country names writes each changed file with a backup")
{
    const TempDir dir;
    auto source = OpenCountries(dir);
    source.Table().Set(1, source.CountryColumn(0), Named("Hund"));
    source.Table().Set(0, source.CountryColumn(1), Named("Lupo"));
    const auto saved = source.Save(SaveOptions{});
    CHECK(saved.written.size() == 4);   // with the proto and root names files, put in vnum order
    CHECK(saved.backups.size() == 4);
    CHECK(eterproto::ReadFile(dir.Path() / "de" / "mob_names.txt") == "VNUM\tLOCALE_NAME\r\n101\tHund\r\n102\tWolf DE\r\n");
    CHECK(eterproto::ReadFile(dir.Path() / "it" / "mob_names.txt") == "VNUM\tLOCALE_NAME\r\n101\tCane\r\n102\tLupo\r\n");
    CHECK(source.Table().DirtyCount() == 0);

    // A country file that can't be written keeps everything as it was, and the edits stay unsaved.
    source.Table().Set(1, source.CountryColumn(1), Named("Cane 2"));
    std::filesystem::create_directories(dir.Path() / "it" / "mob_names.txt.tmp");
    CHECK_THROWS_WITH(source.Save(SaveOptions{ false }), doctest::Contains("nothing was saved"));
    CHECK(source.Table().DirtyCount() == 1);
}

TEST_CASE("Added and renumbered rows carry their country names")
{
    const TempDir dir;
    auto source = OpenCountries(dir);
    const auto copy = source.Table().Duplicate(0);
    source.Table().Set(copy, Col(Mob(), "VNUM"), Number(555));
    CHECK(source.RenderCountry(0) == "VNUM\tLOCALE_NAME\r\n102\tWolf DE\r\n555\tWolf DE\r\n");
    CHECK(source.RenderCountry(1) == "VNUM\tLOCALE_NAME\r\n101\tCane\r\n"); // 102 has no it name, so neither has its copy
}

TEST_CASE("Rows from a binary save as txt and names files next to it")
{
    const TempDir dir;
    Seed(dir);
    const auto rows = TextSource::Open(Mob(), dir.Path()).Table().LiveRows();
    const TempDir bin;
    REQUIRE(eterproto::WriteFile(bin.Path() / "mob_names.txt", "old names"));
    auto source = TextSource::FromBinary(Mob(), bin.Path(), rows);
    CHECK(source.Table().Size() == 2);
    CHECK(source.Table().DirtyCount() == 0);
    // In vnum order.
    CHECK(source.Table().At(0)[Col(Mob(), "VNUM")].number == 101);
    CHECK(source.Table().At(1)[Col(Mob(), "locale_name")].text == "Wolf EN");

    // Save writes both files although nothing was edited; an existing one keeps a backup.
    const auto saved = source.Save(SaveOptions{});
    CHECK(saved.written.size() == 2);
    CHECK(saved.backups.size() == 1);
    CHECK(eterproto::ReadFile(bin.Path() / "mob_names.txt")->find("102\tWolf EN") != std::string::npos);
    CHECK(eterproto::ReadFile(bin.Path() / "mob_proto.txt")->starts_with("VNUM\tNAME"));
    CHECK(source.Save(SaveOptions{}).written.empty());
}

TEST_CASE("Rows from a binary keep a name that ends in a space")
{
    const TempDir dir;
    Seed(dir);
    auto rows = TextSource::Open(Mob(), dir.Path()).Table().LiveRows();
    rows[0][Col(Mob(), "locale_name")].text = "Cave 9 ";
    const TempDir bin;
    const auto source = TextSource::FromBinary(Mob(), bin.Path(), rows);
    CHECK(source.Table().At(1)[Col(Mob(), "locale_name")].text == "Cave 9 ");   // 102, after 101
}

TEST_CASE("A dropped names file updates the names it has, as one undo step")
{
    const TempDir dir;
    Seed(dir);
    REQUIRE(eterproto::WriteFile(dir.Path() / "other_names.txt", "VNUM\tLOCALE_NAME\r\n101\tHund\r\n555\tNobody\r\n"));
    auto source = TextSource::Open(Mob(), dir.Path());
    CHECK(source.ReplaceNames(dir.Path() / "other_names.txt", std::nullopt) == 1);
    CHECK(source.Table().At(1)[Col(Mob(), "locale_name")].text == "Hund");
    CHECK(source.Table().At(0)[Col(Mob(), "locale_name")].text == "Wolf EN"); // not in the dropped file: unchanged
    CHECK(source.RenderNames().find("101\tHund") != std::string::npos);
    REQUIRE(source.Table().Undo());
    CHECK(source.Table().At(1)[Col(Mob(), "locale_name")].text == "Dog EN");
    CHECK_THROWS(source.ReplaceNames(dir.Path() / "missing.txt", std::nullopt));
}

TEST_CASE("A dropped country names file fills that country and saves into it")
{
    const TempDir dir;
    auto source = OpenCountries(dir);
    REQUIRE(eterproto::WriteFile(dir.Path() / "de" / "mob_names.txt", "VNUM\tLOCALE_NAME\r\n102\tWolf DE\r\n101\tHund\r\n"));
    CHECK(source.ReplaceNames(dir.Path() / "de" / "mob_names.txt", 0) == 2);
    CHECK(source.Table().At(1)[source.CountryColumn(0)].text == "Hund");
    CHECK(source.Table().At(1)[source.CountryColumn(0)].extra == 1);
    source.Table().Set(0, source.CountryColumn(0), Named("Wolf DE 2"));
    CHECK_NOTHROW(source.Save(SaveOptions{ false }));   // the file was re-read when dropped: no "changed on disk"
    CHECK(eterproto::ReadFile(dir.Path() / "de" / "mob_names.txt") == "VNUM\tLOCALE_NAME\r\n101\tHund\r\n102\tWolf DE 2\r\n");
}

TEST_CASE("A partial names file dropped from the country's own folder keeps the country's other names")
{
    const TempDir dir;
    auto source = OpenCountries(dir);
    // The country file loses 102 on disk (another tool rewrote it); dropping it changes 101 only.
    REQUIRE(eterproto::WriteFile(dir.Path() / "de" / "mob_names.txt", "VNUM\tLOCALE_NAME\r\n101\tHund\r\n"));
    CHECK(source.ReplaceNames(dir.Path() / "de" / "mob_names.txt", 0) == 1);
    CHECK(source.Table().At(0)[source.CountryColumn(0)].text == "Wolf DE");
    CHECK(source.Table().At(0)[source.CountryColumn(0)].extra == 1);
    CHECK(source.RenderCountry(0) == "VNUM\tLOCALE_NAME\r\n101\tHund\r\n102\tWolf DE\r\n");
    source.Table().Undo();   // nothing edited now, but the file still lacks what the table shows
    CHECK(source.PendingWrite());
    CHECK(source.Save(SaveOptions{ false }).written.size() == 3);   // with the proto and root names, put in vnum order
    CHECK_FALSE(source.PendingWrite());
    const auto reopened = TextSource::OpenCountries(Mob(), dir.Path(), { "de", "it" });
    CHECK(reopened.Table().At(1)[reopened.CountryColumn(0)].text == "Wolf DE");
    CHECK(reopened.Table().At(1)[reopened.CountryColumn(0)].extra == 1);
}

TEST_CASE("A country names file from another folder fills the column and saves into the workspace's file")
{
    const TempDir dir;
    auto source = OpenCountries(dir);
    const TempDir client;
    std::filesystem::create_directories(client.Path() / "de");
    const auto dropped = client.Path() / "de" / "mob_names.txt";
    REQUIRE(eterproto::WriteFile(dropped, "VNUM\tLOCALE_NAME\r\n101\tHund\r\n"));
    CHECK(source.ReplaceNames(dropped, 0) == 1);
    source.Save(SaveOptions{ false });
    CHECK(eterproto::ReadFile(dir.Path() / "de" / "mob_names.txt") == "VNUM\tLOCALE_NAME\r\n101\tHund\r\n102\tWolf DE\r\n");
    CHECK(eterproto::ReadFile(dropped) == "VNUM\tLOCALE_NAME\r\n101\tHund\r\n");
}

TEST_CASE("A txt with another name opens and saves itself, with the names file given")
{
    const TempDir dir;
    Seed(dir);
    REQUIRE(eterproto::WriteFile(dir.Path() / "mob_proto (1).txt", kMobText));
    REQUIRE(eterproto::WriteFile(dir.Path() / "mob_names (1).txt", "VNUM\tLOCALE_NAME\r\n101\tHund\r\n"));
    auto source = TextSource::Open(Mob(), dir.Path(), eterproto::app::NamesLayout{ dir.Path() / "mob_names (1).txt", {}, dir.Path() / "mob_proto (1).txt" });
    CHECK(source.TextFile() == dir.Path() / "mob_proto (1).txt");
    CHECK(source.Table().At(1)[Col(Mob(), "locale_name")].text == "Hund");
    source.Table().Set(0, Col(Mob(), "NAME"), Text("Wolfy"));
    source.Save(SaveOptions{ false });
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto (1).txt")->find("Wolfy") != std::string::npos);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") == kMobText);
}

TEST_CASE("A name ending in a space is quoted at the end of a names line, so it reads back whole")
{
    const TempDir dir;
    Seed(dir, kMobText, "VNUM\tLOCALE_NAME\r\n102\tWolf EN\r\n101\tDog EN\r\n");
    auto source = TextSource::Open(Mob(), dir.Path());
    source.Table().Set(0, Col(Mob(), "locale_name"), Text("Cave 9 "));
    CHECK(source.RenderNames() == "VNUM\tLOCALE_NAME\r\n102\t\"Cave 9 \"\r\n101\tDog EN\r\n");
    source.Save(SaveOptions{ false });
    CHECK(TextSource::Open(Mob(), dir.Path()).Table().At(1)[Col(Mob(), "locale_name")].text == "Cave 9 ");   // 102, after 101
}
