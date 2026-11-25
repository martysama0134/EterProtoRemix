#include <doctest/doctest.h>

#include "Config.h"
#include "JsonWriter.h"
#include "Workspace.h"
#include "WorkspaceConfig.h"

#include <eterproto/File.h>
#include <eterproto/Json.h>
#include <eterproto/TextRow.h>

#include <filesystem>
#include <random>

using eterproto::app::SetWorkspaceSchema;

namespace {

class TempDir
{
public:
    TempDir()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("eterproto_ws_" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir()
    {
        std::error_code ec;
        std::filesystem::permissions(path_ / "eterproto.json", std::filesystem::perms::owner_write, std::filesystem::perm_options::add, ec);
        std::filesystem::remove_all(path_, ec);
    }
    std::filesystem::path File() const { return path_ / "eterproto.json"; }

private:
    std::filesystem::path path_;
};

}

TEST_CASE("WriteJsonValue writes every JSON type back")
{
    const auto json = eterproto::Json::Parse(R"({"a": [1, -2, 1.5, true, false, null, "x\"y"], "b": {}, "c": []})");
    eterproto::app::JsonWriter writer;
    eterproto::app::WriteJsonValue(writer, json);
    const auto back = eterproto::Json::Parse(writer.Text());
    const auto& items = back.Find("a")->Items();
    REQUIRE(items.size() == 7);
    CHECK(items[1].Integer() == -2);
    CHECK(items[2].Number() == 1.5);
    CHECK(items[5].IsNull());
    CHECK(items[6].String() == "x\"y");
    CHECK(back.Find("b")->IsObject());
    CHECK(back.Find("c")->IsArray());
}

TEST_CASE("SetWorkspaceSchema creates the file")
{
    const TempDir dir;
    SetWorkspaceSchema(dir.File(), "r207");
    const auto json = eterproto::Json::Parse(*eterproto::ReadFile(dir.File()));
    CHECK(json.Find("schema")->String() == "r207");
    CHECK(json.Members().size() == 1);
}

TEST_CASE("SetWorkspaceSchema keeps the other keys and their order")
{
    const TempDir dir;
    eterproto::WriteFile(dir.File(), "\xEF\xBB\xBF" R"({"codepage": "de", "schema": "r156", "sql": {"via": "ssh", "host": "h", "database": "d"}, "_note": "mine"})");
    SetWorkspaceSchema(dir.File(), "r199");
    const auto json = eterproto::Json::Parse(*eterproto::ReadFile(dir.File()));
    const auto& members = json.Members();
    REQUIRE(members.size() == 4);
    CHECK(members[0].first == "codepage");
    CHECK(members[1].first == "schema");
    CHECK(members[1].second.String() == "r199");
    CHECK(members[2].second.Find("host")->String() == "h");
    CHECK(members[3].second.String() == "mine");
    CHECK(eterproto::app::LoadConfig(dir.File()).schemaRef == "r199");
}

TEST_CASE("SetWorkspaceSchema refuses a read-only or malformed file and leaves it unchanged")
{
    const TempDir dir;
    const std::string original = R"({"schema": "r156"})";
    eterproto::WriteFile(dir.File(), original);
    std::filesystem::permissions(dir.File(), std::filesystem::perms::all, std::filesystem::perm_options::remove); // = read-only on Windows
    CHECK_THROWS_AS(SetWorkspaceSchema(dir.File(), "r207"), eterproto::app::ConfigError);
    CHECK(eterproto::ReadFile(dir.File()) == original);
    std::filesystem::permissions(dir.File(), std::filesystem::perms::owner_write, std::filesystem::perm_options::add);

    eterproto::WriteFile(dir.File(), "{ bad");
    CHECK_THROWS_WITH_AS(SetWorkspaceSchema(dir.File(), "r207"), doctest::Contains("eterproto.json"), eterproto::app::ConfigError);
    CHECK(eterproto::ReadFile(dir.File()) == std::string("{ bad"));
}

namespace {

class Folder
{
public:
    Folder()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("eterproto_wsref_" + std::to_string(random()));
        std::filesystem::create_directories(path_ / "schemas");
    }
    ~Folder() { std::filesystem::remove_all(path_); }
    const std::filesystem::path& Path() const { return path_; }

private:
    std::filesystem::path path_;
};

}

TEST_CASE("TextHeaderMismatch compares the txt header with the profile's columns")
{
    const Folder dir;
    const auto schema = eterproto::app::LoadProfileSchema("builtin:r156", {});
    const auto& mob = schema.GetProto("mob");
    CHECK_FALSE(eterproto::app::TextHeaderMismatch(mob, dir.Path())); // no file: nothing to compare
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", eterproto::TextHeader(mob) + "\r\n101\tDog\r\n");
    CHECK_FALSE(eterproto::app::TextHeaderMismatch(mob, dir.Path()));
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", "Vnum\tName\tRank\r\n");
    CHECK(eterproto::app::TextHeaderMismatch(mob, dir.Path()) == std::string("mob_proto.txt: column 1 is \"Vnum\", the profile expects \"VNUM\""));
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", eterproto::TextHeader(mob) + "\tEXTRA\r\n");
    CHECK(eterproto::app::TextHeaderMismatch(mob, dir.Path())->find("columns, the profile expects") != std::string::npos);
}

TEST_CASE("ProfileReference saves a name when it finds the same profile, else builtin: or a path")
{
    const Folder dir;
    const eterproto::app::ProfileSearch search{ dir.Path(), dir.Path(), {} };
    const auto r207Id = eterproto::app::ResolveProfile("r207", search);
    CHECK(eterproto::app::ProfileReference(r207Id, search, dir.Path()) == "r207");

    eterproto::WriteFile(dir.Path() / "schemas" / "r156.json", R"({"eterproto": 1, "extends": "r156"})");
    const auto builtin = eterproto::app::ResolveProfile("builtin:r156", search);
    CHECK(eterproto::app::ProfileReference(builtin, search, dir.Path()) == "builtin:r156");
    const auto shadow = eterproto::app::ResolveProfile("r156", search);
    CHECK(eterproto::app::ProfileReference(shadow, search, dir.Path()) == "r156");

    const Folder other;
    eterproto::WriteFile(other.Path() / "mine.json", R"({"eterproto": 1, "extends": "r207"})");
    const auto outside = eterproto::app::ResolveProfile(eterproto::PathToUtf8(other.Path() / "mine.json"), search);
    CHECK(eterproto::app::ProfileReference(outside, search, dir.Path()) == eterproto::PathToUtf8((other.Path() / "mine.json").generic_wstring()));
    std::filesystem::create_directories(dir.Path() / "sub");
    eterproto::WriteFile(dir.Path() / "sub" / "near.json", R"({"eterproto": 1, "extends": "r207"})");
    const auto near = eterproto::app::ResolveProfile("sub/near.json", search);
    CHECK(eterproto::app::ProfileReference(near, search, dir.Path()) == "sub/near.json");
}
