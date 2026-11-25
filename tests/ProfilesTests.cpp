#include <doctest/doctest.h>

#include "Profiles.h"

#include <eterproto/File.h>

#include <algorithm>
#include <filesystem>
#include <random>

using eterproto::app::LoadProfile;
using eterproto::app::LoadProfileSchema;
using eterproto::app::ProfileError;
using eterproto::app::ProfileSearch;

namespace {

class TempDir
{
public:
    TempDir()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("eterproto_profiles_" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() { std::filesystem::remove_all(path_); }
    const std::filesystem::path& Path() const { return path_; }

private:
    std::filesystem::path path_;
};

void Put(const std::filesystem::path& file, std::string_view text)
{
    std::filesystem::create_directories(file.parent_path());
    REQUIRE(eterproto::WriteFile(file, text));
}

// A tiny standalone profile: one token table, one proto.
constexpr std::string_view kMini = R"({
  "eterproto": 1,
  "description": "mini",
  "tokens": { "t": ["A", "B"] },
  "protos": { "p": { "columns": [ { "txt": "VNUM", "unbound": true }, { "txt": "T", "kind": "enum", "tokens": "t", "unbound": true } ] } }
})";

ProfileSearch In(const TempDir& dir)
{
    return { dir.Path() / "base", dir.Path() / "ws", dir.Path() / "exe" };
}

}

TEST_CASE("A built-in profile loads with no files on disk")
{
    const TempDir dir;
    eterproto::app::LoadedProfile info;
    const auto schema = LoadProfileSchema("r156", In(dir), &info);
    CHECK(schema.FindProto("item"));
    CHECK(schema.FindProto("mob"));
    CHECK(info.id.builtin);
    CHECK(info.id.Label() == "r156");
    CHECK(info.chain.size() == 1);
    CHECK_FALSE(info.description.empty());
}

TEST_CASE("An extends chain of three files merges in order")
{
    const TempDir dir;
    const auto schemas = dir.Path() / "base" / "schemas";
    Put(schemas / "a.json", kMini);
    Put(schemas / "b.json", R"({"eterproto": 1, "extends": "a", "description": "b", "tokens": {"u": ["U"]}})");
    Put(schemas / "c.json", R"({"eterproto": 1, "extends": "b", "tokens": {"t": ["X", "Y", "Z"]}})");
    eterproto::app::LoadedProfile info;
    const auto schema = LoadProfileSchema("c", In(dir), &info);
    CHECK(schema.FindTokens("t")->Size() == 3);
    CHECK(schema.FindTokens("u"));
    REQUIRE(info.chain.size() == 3);
    CHECK(info.chain[0].name == "c");
    CHECK(info.chain[1].name == "b");
    CHECK(info.chain[2].name == "a");
    CHECK(info.description == "b"); // inherited from b, c has none
    CHECK_FALSE(info.document.Find("extends"));
}

TEST_CASE("An extends cycle names the chain")
{
    const TempDir dir;
    Put(dir.Path() / "base" / "schemas" / "x.json", R"({"eterproto": 1, "extends": "y"})");
    Put(dir.Path() / "base" / "schemas" / "y.json", R"({"eterproto": 1, "extends": "x"})");
    CHECK_THROWS_WITH_AS(LoadProfile("x", In(dir)), doctest::Contains("cycle: x -> y -> x"), ProfileError);
}

TEST_CASE("A missing base names the referring file")
{
    const TempDir dir;
    Put(dir.Path() / "base" / "schemas" / "z.json", R"({"eterproto": 1, "extends": "nope"})");
    try
    {
        LoadProfile("z", In(dir));
        FAIL("no error");
    }
    catch (const ProfileError& error)
    {
        const std::string message = error.what();
        CHECK(message.find("z.json") != std::string::npos);
        CHECK(message.find("unknown profile \"nope\"") != std::string::npos);
        CHECK(message.find("r156") != std::string::npos); // lists what exists
    }
}

TEST_CASE("A file named like a built-in shadows it and may extend it")
{
    const TempDir dir;
    const auto file = dir.Path() / "ws" / "schemas" / "r156.json";
    Put(file, R"({"eterproto": 1, "extends": "r156", "description": "mine"})");
    const auto loaded = LoadProfile("r156", In(dir));
    CHECK_FALSE(loaded.id.builtin);
    CHECK(std::filesystem::equivalent(loaded.id.file, file));
    REQUIRE(loaded.chain.size() == 2);
    CHECK(loaded.chain[1].builtin);
    CHECK(loaded.description == "mine");

    const auto builtin = LoadProfile("builtin:r156", In(dir));
    CHECK(builtin.id.builtin);
    CHECK(builtin.chain.size() == 1);
    CHECK(builtin.description != "mine");
}

TEST_CASE("Profile names resolve case-insensitively")
{
    const TempDir dir;
    Put(dir.Path() / "exe" / "schemas" / "Mini.json", kMini);
    CHECK(LoadProfile("R156", In(dir)).id.builtin);
    const auto mini = LoadProfile("mini", In(dir));
    CHECK(mini.id.name == "Mini");
}

TEST_CASE("A path outside the searched folders resolves")
{
    const TempDir dir;
    const auto file = dir.Path() / "elsewhere" / "custom.json";
    Put(file, kMini);
    CHECK(LoadProfileSchema(eterproto::PathToUtf8(file), In(dir)).FindProto("p"));
    // Relative paths are relative to baseDir.
    Put(dir.Path() / "base" / "sub" / "rel.json", kMini);
    CHECK(LoadProfile("sub/rel.json", In(dir)).id.name == "rel");
    CHECK_THROWS_AS(LoadProfile("sub/missing.json", In(dir)), eterproto::SchemaReadError);
}

TEST_CASE("Search order: config folder, workspace, exe folder, built-in")
{
    const TempDir dir;
    const auto search = In(dir);
    Put(search.exeDir / "schemas" / "dup.json", R"({"eterproto": 1, "extends": "r156", "description": "exe"})");
    Put(search.workspace / "schemas" / "dup.json", R"({"eterproto": 1, "extends": "r156", "description": "ws"})");
    Put(search.baseDir / "schemas" / "dup.json", R"({"eterproto": 1, "extends": "r156", "description": "base"})");
    CHECK(LoadProfile("dup", search).description == "base");
    std::filesystem::remove(search.baseDir / "schemas" / "dup.json");
    CHECK(LoadProfile("dup", search).description == "ws");
    std::filesystem::remove(search.workspace / "schemas" / "dup.json");
    CHECK(LoadProfile("dup", search).description == "exe");
}

TEST_CASE("The built-in profiles are r156, r199 and r207")
{
    std::vector<std::string> names;
    for (const auto& listing : eterproto::app::ListProfiles({}))
        if (listing.id.builtin)
            names.push_back(listing.id.name);
    CHECK(names == std::vector<std::string>{ "r156", "r199", "r207" });
}

TEST_CASE("An unknown profile names the known ones")
{
    CHECK_THROWS_WITH_AS(LoadProfileSchema("nope", {}), doctest::Contains("unknown profile \"nope\" (known: r156, r199, r207)"), ProfileError);
}

TEST_CASE("ListProfiles lists built-ins and files, marking shadowed ones")
{
    const TempDir dir;
    Put(dir.Path() / "ws" / "schemas" / "r156.json", R"({"eterproto": 1, "extends": "r156", "description": "mine"})");
    Put(dir.Path() / "ws" / "schemas" / "mini.json", kMini);
    const auto list = eterproto::app::ListProfiles(In(dir));
    const auto count = [&](std::string_view name, bool shadowed) {
        return std::count_if(list.begin(), list.end(), [&](const eterproto::app::ProfileListing& p) { return p.id.name == name && p.shadowed == shadowed; });
    };
    CHECK(count("r156", false) == 1);
    CHECK(count("r156", true) == 1);
    CHECK(count("mini", false) == 1);
    const auto mini = std::find_if(list.begin(), list.end(), [](const auto& p) { return p.id.name == "mini"; });
    CHECK(mini->description == "mini");
}

TEST_CASE("ListProfiles gives the size of the structs each profile writes")
{
    const TempDir dir;
    Put(dir.Path() / "ws" / "schemas" / "mine.json", R"({"eterproto": 1, "extends": "r199", "description": "mine"})");
    Put(dir.Path() / "ws" / "schemas" / "mini.json", kMini);
    Put(dir.Path() / "ws" / "schemas" / "broken.json", R"({"eterproto": 1, "extends": "missing"})");
    const auto list = eterproto::app::ListProfiles(In(dir));
    const auto structs = [&](std::string_view name) {
        const auto found = std::find_if(list.begin(), list.end(), [&](const auto& p) { return p.id.name == name; });
        REQUIRE(found != list.end());
        return found->structs;
    };
    CHECK(structs("r156") == "item r156, mob r255");
    CHECK(structs("r207") == "item r207, mob r292");
    CHECK(structs("r199") == "item r199, mob r288");
    CHECK(structs("mine") == "item r199, mob r288");
    CHECK(structs("mini").empty());
    CHECK(structs("broken").empty());
}

TEST_CASE("A profile's label shows next to its name")
{
    const TempDir dir;
    std::string labelled(kMini);
    labelled.replace(labelled.find(R"("description")"), 0, R"("label": "2030", )");
    Put(dir.Path() / "ws" / "schemas" / "p.json", labelled);
    Put(dir.Path() / "ws" / "schemas" / "q.json", kMini);
    const auto list = eterproto::app::ListProfiles(In(dir));
    const auto find = [&](std::string_view name) {
        const auto found = std::find_if(list.begin(), list.end(), [&](const auto& p) { return p.id.name == name; });
        REQUIRE(found != list.end());
        return *found;
    };
    CHECK(find("p").label == "2030");
    CHECK(eterproto::app::ProfileDisplayName(find("p")) == "p (2030)");
    CHECK(find("q").label.empty());
    CHECK(eterproto::app::ProfileDisplayName(find("q")) == "q");
}

TEST_CASE("Schema errors name the profile chain")
{
    const TempDir dir;
    Put(dir.Path() / "base" / "schemas" / "x.json",
        R"({"eterproto": 1, "extends": "r156", "protos": {"mob": {"binary": {"container": "XXXX"}}}})");
    CHECK_THROWS_WITH(LoadProfileSchema("x", In(dir)), doctest::Contains("x.json (extends r156)"));
}

TEST_CASE("An unknown profile lists the known names")
{
    const TempDir dir;
    CHECK_THROWS_WITH_AS(LoadProfile("nope", In(dir)), doctest::Contains("r156"), ProfileError);
    CHECK_THROWS_WITH_AS(LoadProfile("builtin:nope", In(dir)), doctest::Contains("no built-in profile \"nope\""), ProfileError);
}
