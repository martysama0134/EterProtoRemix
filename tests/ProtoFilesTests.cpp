#include <doctest/doctest.h>

#include "Commands.h"
#include "Profiles.h"
#include "ProtoFiles.h"

#include <eterproto/File.h>

#include <filesystem>
#include <random>
#include <string>
#include <tuple>
#include <vector>

using eterproto::app::ProtoFileKind;

namespace {

class TempDir
{
public:
    TempDir()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("eterproto_files_" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() { std::filesystem::remove_all(path_); }
    const std::filesystem::path& Path() const { return path_; }

private:
    std::filesystem::path path_;
};

// A one-row binary of the profile's proto, written under the given file name.
void WriteBinary(const std::string& profile, const char* protoName, const std::filesystem::path& file)
{
    const auto schema = eterproto::app::LoadProfileSchema(profile, {});
    const auto& proto = schema.GetProto(protoName);
    auto row = proto.MakeRow();
    row[proto.key].number = 101;
    std::vector<eterproto::Row> rows{ row };
    eterproto::Context ctx;
    eterproto::app::Report report;
    eterproto::app::SaveBin(proto, rows, eterproto::app::Paths{ file.parent_path(), &proto }, ctx, report);
    std::filesystem::rename(file.parent_path() / proto.binary->file, file);
}

}

TEST_CASE("Proto files are told apart by content, the proto by name")
{
    const TempDir dir;
    WriteBinary("r199", "item", dir.Path() / "item_proto_new");
    WriteBinary("r156", "mob", dir.Path() / "whatever.bin");
    constexpr std::string_view proto = "VNUM\tNAME\tRANK\r\n101\tDog\tPAWN\r\n";
    constexpr std::string_view names = "VNUM\tLOCALE_NAME\r\n101\tDog\r\n";
    REQUIRE(eterproto::WriteFile(dir.Path() / "item_proto.txt", proto));
    REQUIRE(eterproto::WriteFile(dir.Path() / "item_proto (1).txt", proto));
    REQUIRE(eterproto::WriteFile(dir.Path() / "my mobs.txt", proto));
    REQUIRE(eterproto::WriteFile(dir.Path() / "mob_names.txt", names));
    REQUIRE(eterproto::WriteFile(dir.Path() / "my_item_names_de.txt", names));
    REQUIRE(eterproto::WriteFile(dir.Path() / "nomi.txt", names));
    REQUIRE(eterproto::WriteFile(dir.Path() / "readme.txt", "x"));
    REQUIRE(eterproto::WriteFile(dir.Path() / "item_notes.txt", "This file is a note, not an item proto.\r\n"));
    REQUIRE(eterproto::WriteFile(dir.Path() / "item_empty.txt", ""));

    const auto check = [&](const char* name, ProtoFileKind kind, const char* proto) {
        CAPTURE(name);
        const auto info = eterproto::app::IdentifyProtoFile(dir.Path() / name);
        CHECK(info.kind == kind);
        CHECK(info.proto == proto);
    };
    check("item_proto_new", ProtoFileKind::Binary, "item");
    check("whatever.bin", ProtoFileKind::Binary, "mob");
    check("item_proto.txt", ProtoFileKind::Text, "item");
    check("item_proto (1).txt", ProtoFileKind::Text, "item");
    check("my mobs.txt", ProtoFileKind::Text, "mob");
    check("mob_names.txt", ProtoFileKind::Names, "mob");
    check("my_item_names_de.txt", ProtoFileKind::Names, "item");
    check("nomi.txt", ProtoFileKind::Names, "");
    check("readme.txt", ProtoFileKind::Unknown, "");
    check("item_notes.txt", ProtoFileKind::Unknown, "");
    check("item_empty.txt", ProtoFileKind::Unknown, "");
    CHECK(eterproto::app::IdentifyProtoFile(dir.Path()).kind == ProtoFileKind::Folder);
}

TEST_CASE("A txt's proto comes from its name, else from the profile's header it has")
{
    const TempDir dir;
    const auto schema = eterproto::app::LoadProfileSchema("r156", {});
    std::string header;
    for (const auto& column : schema.GetProto("mob").columns)
        if (column.InText())
            header += (header.empty() ? "" : "\t") + column.label;
    REQUIRE(eterproto::WriteFile(dir.Path() / "export.txt", header + "\r\n"));
    REQUIRE(eterproto::WriteFile(dir.Path() / "other.txt", "A\tB\tC\r\n"));
    CHECK(eterproto::app::ProtoOfText(schema, dir.Path() / "export.txt", "")->name == "mob");
    CHECK(eterproto::app::ProtoOfText(schema, dir.Path() / "export.txt", "item")->name == "item");   // the name says so
    CHECK(eterproto::app::ProtoOfText(schema, dir.Path() / "other.txt", "") == nullptr);
}

TEST_CASE("A txt's names file: the canonical one, or its numbered twin when there is one")
{
    const TempDir dir;
    const auto schema = eterproto::app::LoadProfileSchema("r156", {});
    const auto& item = schema.GetProto("item");
    REQUIRE(eterproto::WriteFile(dir.Path() / "item_names (1).txt", "VNUM\tLOCALE_NAME\r\n"));
    CHECK(eterproto::app::NamesFileFor(dir.Path() / "item_proto.txt", item) == dir.Path() / "item_names.txt");
    CHECK(eterproto::app::NamesFileFor(dir.Path() / "item_proto (1).txt", item) == dir.Path() / "item_names (1).txt");
    CHECK(eterproto::app::NamesFileFor(dir.Path() / "item_proto (2).txt", item) == dir.Path() / "item_names.txt");
    CHECK(eterproto::app::NamesFileFor(dir.Path() / "export.txt", item) == dir.Path() / "item_names.txt");
}

TEST_CASE("A packed file with no folder profile picks the built-in that writes its record size")
{
    const TempDir dir;
    const eterproto::app::ProfileSearch search;
    for (const auto& [profile, item, mob] : std::vector<std::tuple<std::string, std::uint32_t, std::uint32_t>>{
             { "r156", 156, 255 }, { "r199", 199, 288 }, { "r207", 207, 292 } })
    {
        CAPTURE(profile);
        WriteBinary(profile, "item", dir.Path() / ("item_" + profile));
        WriteBinary(profile, "mob", dir.Path() / ("mob_" + profile));
        const auto pickedItem = eterproto::app::PickBinaryProfile(dir.Path() / ("item_" + profile), "item", "", search);
        REQUIRE(pickedItem);
        CHECK(pickedItem->ref == "builtin:" + profile);
        CHECK(pickedItem->stride == item);
        const auto pickedMob = eterproto::app::PickBinaryProfile(dir.Path() / ("mob_" + profile), "mob", "", search);
        REQUIRE(pickedMob);
        CHECK(pickedMob->ref == "builtin:" + profile);
        CHECK(pickedMob->stride == mob);
    }
}

TEST_CASE("A folder profile that no longer exists is named, not silently skipped")
{
    const TempDir dir;
    WriteBinary("r156", "mob", dir.Path() / "mob_proto");
    const eterproto::app::ProfileSearch search;
    const auto stale = eterproto::app::PickBinaryProfile(dir.Path() / "mob_proto", "mob", "gone", search);
    REQUIRE(stale);
    CHECK(stale->ref == "builtin:r156");
    CHECK(stale->note.find("unknown profile \"gone\"") != std::string::npos);
    const auto known = eterproto::app::PickBinaryProfile(dir.Path() / "mob_proto", "mob", "r207", search);
    REQUIRE(known);
    CHECK(known->note.empty());
}

TEST_CASE("A binary opens with the folder's profile when it can read it, else the built-in that writes its size")
{
    const TempDir dir;
    WriteBinary("r199", "item", dir.Path() / "item_proto");
    WriteBinary("r156", "mob", dir.Path() / "mob_proto");
    const eterproto::app::ProfileSearch search;

    const auto item = eterproto::app::PickBinaryProfile(dir.Path() / "item_proto", "item", "r156", search);
    REQUIRE(item);
    CHECK(item->ref == "builtin:r199");   // r156 can't read 199; r199 writes 199
    CHECK(item->stride == 199u);

    const auto mob = eterproto::app::PickBinaryProfile(dir.Path() / "mob_proto", "mob", "r207", search);
    REQUIRE(mob);
    CHECK(mob->ref == "r207");                 // r207 reads mob 255 too: the folder's profile wins
    CHECK(mob->stride == 255u);
}
