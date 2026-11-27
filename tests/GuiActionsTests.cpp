#include <doctest/doctest.h>

#include "Commands.h"
#include "EditFixtures.h"
#include "EditTable.h"
#include "NewWorkspace.h"
#include "Profiles.h"
#include "Snippets.h"
#include "TextSource.h"
#include "Workspace.h"

#include <eterproto/File.h>
#include <eterproto/ProtoFile.h>

#include <filesystem>
#include <random>
#include <string>
#include <vector>

using namespace editfixtures;

namespace {

class TempDir
{
public:
    TempDir()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("eterproto_gui_" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() { std::filesystem::remove_all(path_); }
    const std::filesystem::path& Path() const { return path_; }

private:
    std::filesystem::path path_;
};

std::vector<const eterproto::Proto*> AllProtos(const eterproto::Schema& schema)
{
    std::vector<const eterproto::Proto*> protos;
    for (const auto& proto : schema.Protos())
        protos.push_back(&proto);
    return protos;
}

}

TEST_CASE("A new workspace has the profile's empty txt and names files and opens with that profile")
{
    const TempDir dir;
    const auto folder = dir.Path() / "tutorial";   // created on the way
    const auto schema = eterproto::app::LoadProfileSchema("r207", {});
    const auto written = eterproto::app::CreateWorkspace(folder, AllProtos(schema), "r207");
    CHECK(written.size() == 5);

    for (const auto& proto : schema.Protos())
    {
        CAPTURE(proto.name);
        const auto text = eterproto::ReadFile(folder / eterproto::app::PathFromUtf8(proto.txtFile));
        REQUIRE(text);
        CHECK(*text == eterproto::app::RenderText(proto, {}));
        CHECK(eterproto::ReadFile(folder / eterproto::app::PathFromUtf8(proto.namesFile)) == std::optional<std::string>("VNUM\tLOCALE_NAME\r\n"));
        const auto source = eterproto::app::TextSource::Open(proto, folder);
        CHECK(source.Table().Size() == 0);
    }
    const auto workspace = eterproto::app::ResolveWorkspace(folder, folder, std::nullopt, std::nullopt);
    CHECK(eterproto::app::ResolveProfile(workspace.ref, workspace.search).name == "r207");
}

TEST_CASE("A folder that names no profile uses the built-in whose txt headers it has")
{
    const auto profileOf = [](const std::filesystem::path& folder) {
        const auto workspace = eterproto::app::ResolveWorkspace(folder, folder, std::nullopt, std::nullopt);
        CHECK(workspace.defaulted);
        return std::make_pair(eterproto::app::ResolveProfile(workspace.ref, workspace.search).name, workspace.detected);
    };
    const auto r207 = eterproto::app::LoadProfileSchema("r207", {});
    const auto r156 = eterproto::app::LoadProfileSchema("r156", {});

    // Like the txt saved next to a packed item_proto: no eterproto.json. r199 and r207 have the same txt headers; the
    // packed file's record size says which.
    const auto& item207 = r207.GetProto("item");
    for (const std::uint32_t stride : { 207u, 199u })
    {
        CAPTURE(stride);
        const TempDir other;
        REQUIRE(eterproto::WriteFile(other.Path() / "item_proto.txt", eterproto::app::RenderText(item207, {})));
        eterproto::WriteBytes(other.Path() / "item_proto", eterproto::WriteItemProto({ 1, stride, std::vector<std::byte>(stride) }, item207.binary->key));
        CHECK(profileOf(other.Path()) == std::make_pair("r" + std::to_string(stride), true));
    }

    const TempDir standard;
    REQUIRE(eterproto::WriteFile(standard.Path() / "item_proto.txt", eterproto::app::RenderText(r156.GetProto("item"), {})));
    CHECK(profileOf(standard.Path()) == std::make_pair(std::string("r156"), false));

    // Headers of no profile, or no txt: the default, whose header errors then say what is wrong.
    const TempDir unknown;
    REQUIRE(eterproto::WriteFile(unknown.Path() / "item_proto.txt", "Vnum\tName\n1\tYang\n"));
    CHECK(profileOf(unknown.Path()) == std::make_pair(std::string("r156"), false));
    const TempDir empty;
    CHECK(profileOf(empty.Path()) == std::make_pair(std::string("r156"), false));
}

TEST_CASE("A new workspace never overwrites a file that is already there")
{
    const TempDir dir;
    const auto schema = eterproto::app::LoadProfileSchema("r156", {});
    REQUIRE(eterproto::WriteFile(dir.Path() / "mob_names.txt", "VNUM\tLOCALE_NAME\r\n101\tWolf\r\n"));
    CHECK_THROWS_WITH(eterproto::app::CreateWorkspace(dir.Path(), AllProtos(schema), "r156"), doctest::Contains("mob_names.txt is already there"));
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "item_proto.txt"));   // nothing written
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "eterproto.json"));
    CHECK(eterproto::ReadFile(dir.Path() / "mob_names.txt") == std::optional<std::string>("VNUM\tLOCALE_NAME\r\n101\tWolf\r\n"));

    // An eterproto.json already there is kept as it is when it names the same profile, and refused when it names another.
    const TempDir other;
    REQUIRE(eterproto::WriteFile(other.Path() / "eterproto.json", R"({ "schema": "r207", "codepage": "de" })"));
    CHECK_THROWS_WITH(eterproto::app::CreateWorkspace(other.Path(), AllProtos(schema), "r156"), doctest::Contains("uses profile r207"));
    const TempDir same;
    REQUIRE(eterproto::WriteFile(same.Path() / "eterproto.json", R"({ "schema": "r156", "codepage": "de" })"));
    CHECK(eterproto::app::CreateWorkspace(same.Path(), AllProtos(schema), "r156").size() == 4);
    CHECK(eterproto::ReadFile(same.Path() / "eterproto.json") == std::optional<std::string>(R"({ "schema": "r156", "codepage": "de" })"));
    const TempDir unnamed;   // one without "schema" gets it, the other keys stay
    REQUIRE(eterproto::WriteFile(unnamed.Path() / "eterproto.json", R"({ "codepage": "de" })"));
    CHECK(eterproto::app::CreateWorkspace(unnamed.Path(), AllProtos(schema), "r156").size() == 5);
    const auto config = eterproto::ReadFile(unnamed.Path() / "eterproto.json");
    REQUIRE(config);
    CHECK(config->find("\"schema\": \"r156\"") != std::string::npos);
    CHECK(config->find("\"codepage\": \"de\"") != std::string::npos);
}

TEST_CASE("Rows copy as txt lines, names lines or an SQL upsert of just those rows")
{
    const auto& mob = Reference().GetProto("mob");
    eterproto::app::EditTable table(mob);
    std::vector<eterproto::Row> rows;
    for (const auto vnum : { 101, 102, 103 })
    {
        auto row = mob.MakeRow();
        row[Col(mob, "VNUM")].number = vnum;
        row[Col(mob, "NAME")].text = "wolf";
        row[mob.locale].text = "Wolf " + std::to_string(vnum);
        rows.push_back(row);
    }
    table.Load(rows, {});
    const std::vector<std::size_t> picked{ 2, 0 };   // the order they are shown in

    using eterproto::app::SnippetFormat;
    CHECK(eterproto::app::RowsSnippet(table, picked, SnippetFormat::Text, {}) == table.FormatRow(2) + "\r\n" + table.FormatRow(0) + "\r\n");
    CHECK(eterproto::app::RowsSnippet(table, picked, SnippetFormat::Names, {}) == "103\tWolf 103\r\n101\tWolf 101\r\n");
    const auto sql = eterproto::app::RowsSnippet(table, picked, SnippetFormat::Sql, {});
    CHECK(sql.starts_with("START TRANSACTION;\nINSERT INTO `mob_proto` ("));
    CHECK(sql.find("\n(103, ") != std::string::npos);
    CHECK(sql.find("(101, ") != std::string::npos);
    CHECK(sql.find("(102, ") == std::string::npos);
    CHECK(sql.ends_with("COMMIT;\n"));
    CHECK(eterproto::app::RowsSnippet(table, {}, SnippetFormat::Sql, {}).empty());
}
