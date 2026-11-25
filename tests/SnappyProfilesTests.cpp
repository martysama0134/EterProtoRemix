#include <doctest/doctest.h>

#include "Commands.h"
#include "Migrate.h"
#include "Profiles.h"

#include <eterproto/Binary.h>
#include <eterproto/File.h>
#include <eterproto/ProtoFile.h>
#include <eterproto/TextRow.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>

using eterproto::app::Paths;
using eterproto::app::Report;

namespace {

const eterproto::Schema& Profile(std::string_view name)
{
    static std::map<std::string, eterproto::Schema, std::less<>> cache;
    if (const auto it = cache.find(name); it != cache.end())
        return it->second;
    return cache.emplace(std::string(name), eterproto::app::LoadProfileSchema(name, {})).first->second;
}

class TempDir
{
public:
    TempDir()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("eterproto_snappy_" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() { std::filesystem::remove_all(path_); }
    const std::filesystem::path& Path() const { return path_; }

private:
    std::filesystem::path path_;
};

template <class T>
T At(const std::vector<std::byte>& bytes, std::size_t offset)
{
    T value{};
    std::memcpy(&value, bytes.data() + offset, sizeof(T));
    return value;
}

std::size_t ColumnOf(const eterproto::Proto& proto, std::string_view field)
{
    const auto index = proto.Find(field);
    REQUIRE_MESSAGE(index != eterproto::kNoColumn, field);
    return index;
}

// Every numeric column gets its own small value, so a field at the wrong offset shows.
eterproto::Row DistinctRow(const eterproto::Proto& proto)
{
    auto row = proto.MakeRow();
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
    {
        const auto& column = proto.columns[i];
        switch (column.kind)
        {
        case eterproto::Kind::Text:
        case eterproto::Kind::LocaleName:
            row[i].text = "T" + std::to_string(i);
            break;
        case eterproto::Kind::Real:
            row[i].real = 1.5f + static_cast<float>(i);
            break;
        default:
            row[i].number = static_cast<std::int64_t>(i % 100) + 1;
            break;
        }
    }
    row[ColumnOf(proto, "vnum")].number = 1000;
    return row;
}

std::vector<std::byte> Encode(const eterproto::Proto& proto, const char* layoutName, const eterproto::Row& row)
{
    const auto* const layout = proto.binary->FindReadable(layoutName);
    REQUIRE_MESSAGE(layout, layoutName);
    std::vector<std::byte> record(layout->size);
    eterproto::Context ctx(true);
    eterproto::EncodeRecord(proto, eterproto::Bind(proto, *layout), row, record, ctx);
    return record;
}

}

TEST_CASE("Every shipped profile loads")
{
    for (const auto* const name : { "r156", "r199", "r207" })
    {
        CAPTURE(name);
        CHECK_NOTHROW(Profile(name));
    }
}

TEST_CASE("r156, r199 and r207 list with their label and description")
{
    const auto list = eterproto::app::ListProfiles({});
    const auto find = [&](std::string_view name) {
        const auto found = std::find_if(list.begin(), list.end(), [&](const auto& p) { return p.id.builtin && p.id.name == name; });
        REQUIRE(found != list.end());
        return *found;
    };
    CHECK(eterproto::app::ProfileDisplayName(find("r156")) == "r156 (standard)");
    CHECK(find("r156").description == "item r156 / mob r255, LZO; reads item r152/r158, mob r235-r276");
    CHECK(find("r156").structs == "item r156, mob r255");
    CHECK(eterproto::app::ProfileDisplayName(find("r199")) == "r199 (2024)");
    CHECK(find("r199").description == "item r199 / mob r288, Snappy; reads item r207, mob r255-r292. Classic txt columns plus the new fields; AI_FLAG is one 64-bit column.");
    CHECK(find("r199").structs == "item r199, mob r288");
    CHECK(eterproto::app::ProfileDisplayName(find("r207")) == "r207 (2026)");
    CHECK(find("r207").description == "item r207 / mob r292, Snappy; reads item r199, mob r255-r288. Classic txt columns plus the new fields; AI_FLAG is one 64-bit column.");
    CHECK(find("r207").structs == "item r207, mob r292");
}

TEST_CASE("Structs are named by size and labelled")
{
    const std::map<std::string, std::string> labels = {
        { "r152", "2007" }, { "r156", "standard, 2012" }, { "r158", "2016" }, { "r199", "2024" }, { "r207", "2026" },
        { "r235", "2007" }, { "r255", "standard, 2011" }, { "r256", "2014" }, { "r262", "2015" }, { "r263", "2016BR" },
        { "r266", "2016" }, { "r275", "2017" }, { "r276", "2017" }, { "r284", "2022" }, { "r288", "2024" }, { "r292", "2026" },
    };
    std::size_t seen = 0;
    for (const auto* const profile : { "r156", "r199", "r207" })
        for (const auto& proto : Profile(profile).Protos())
            for (const auto* const layout : proto.binary->Readable())
            {
                CAPTURE(profile);
                CAPTURE(layout->name);
                REQUIRE(labels.contains(layout->name));
                CHECK(layout->label == labels.at(layout->name));
                CHECK(layout->name == "r" + std::to_string(layout->size));
                ++seen;
            }
    CHECK(seen == 30); // r156: item 3, mob 7; r199 and r207: item 2, mob 8 each
    for (const auto* const profile : { "r156", "r199", "r207" })
        for (const auto& proto : Profile(profile).Protos())
            CHECK(proto.server == nullptr);   // built-ins describe the client; the db server kit adds its structs
}

TEST_CASE("r199 / r207 layout sizes match the C++ structs")
{
    const auto& schema = Profile("r207");
    for (const auto [name, size] : std::initializer_list<std::pair<const char*, std::size_t>>{
             { "r199", 199 }, { "r207", 207 }, { "r255", 255 }, { "r256", 256 },
             { "r262", 262 }, { "r266", 266 }, { "r276", 276 }, { "r284", 284 },
             { "r288", 288 }, { "r292", 292 } })
    {
        CAPTURE(name);
        REQUIRE(schema.FindLayout(name));
        CHECK(schema.FindLayout(name)->size == size);
    }
}

TEST_CASE("r199 / r207 offsets match the C++ structs")
{
    const auto& schema = Profile("r207");
    const auto offset = [&](const char* layout, const char* field) {
        const auto* const leaf = schema.FindLayout(layout)->Find(field);
        REQUIRE_MESSAGE(leaf, layout << "." << field);
        return leaf->offset;
    };
    CHECK(offset("r199", "limits[0].type") == 86);
    CHECK(offset("r199", "applies[0].type") == 96);
    CHECK(offset("r199", "values[0]") == 120);
    CHECK(offset("r199", "sockets[0]") == 160);
    CHECK(offset("r199", "refined_vnum") == 184);
    CHECK(offset("r199", "refine_set") == 188);
    CHECK(offset("r199", "material67") == 190);
    CHECK(offset("r199", "magic_pct") == 194);
    CHECK(offset("r199", "mask_type") == 197);
    CHECK(offset("r199", "mask_subtype") == 198);
    CHECK(offset("r207", "unk_207[0]") == 184);
    CHECK(offset("r207", "refined_vnum") == 192);
    CHECK(offset("r207", "refine_set") == 196);
    CHECK(offset("r207", "material67") == 198);
    CHECK(offset("r207", "magic_pct") == 202);
    CHECK(offset("r207", "specular") == 203);
    CHECK(offset("r207", "socket_pct") == 204);
    CHECK(offset("r207", "mask_type") == 205);
    CHECK(offset("r207", "mask_subtype") == 206);
    CHECK(offset("r292", "ai_flags") == 84);
    CHECK(schema.FindLayout("r292")->Find("ai_flags")->size == 8); // both AI words
    CHECK(offset("r292", "resist_fist") == 129);
    CHECK(offset("r292", "resist_bleeding") == 142);
    CHECK(offset("r292", "elementals[0]") == 143);
    CHECK(offset("r292", "resist_dark") == 149);
    CHECK(offset("r292", "folder") == 163);
    CHECK(offset("r292", "dam_multiply") == 228);
    CHECK(offset("r292", "skills[0].vnum") == 248);
    CHECK(offset("r292", "hit_range") == 282);
    CHECK(offset("r292", "sungma_ht") == 286);
    CHECK(offset("r292", "unk_r292") == 288);
    CHECK(offset("r255", "resist_sword") == 118);
    CHECK(offset("r255", "folder") == 140);
    CHECK(offset("r255", "dam_multiply") == 205);
    CHECK(offset("r255", "skills[0].vnum") == 225);
}

TEST_CASE("Each r199 / r207 layout encodes columns at the C++ offsets and decodes back")
{
    const auto& schema = Profile("r207");
    const auto& item = schema.GetProto("item");
    const auto& mob = schema.GetProto("mob");

    const auto itemRow = DistinctRow(item);
    for (const auto* const layout : { "r199", "r207" })
    {
        CAPTURE(layout);
        const auto record = Encode(item, layout, itemRow);
        const auto tail = std::string_view(layout) == "r207" ? 8 : 0;
        CHECK(At<std::uint32_t>(record, 0) == 1000);
        CHECK(At<std::uint16_t>(record, 96) == itemRow[ColumnOf(item, "applies[0].type")].number);
        CHECK(At<std::int32_t>(record, 120) == itemRow[ColumnOf(item, "values[0]")].number);
        CHECK(At<std::int32_t>(record, 180) == itemRow[ColumnOf(item, "sockets[5]")].number);
        CHECK(At<std::uint32_t>(record, 184 + tail) == itemRow[ColumnOf(item, "refined_vnum")].number);
        CHECK(At<std::uint32_t>(record, 190 + tail) == itemRow[ColumnOf(item, "material67")].number);
        CHECK(At<std::uint8_t>(record, 198 + tail) == itemRow[ColumnOf(item, "mask_subtype")].number);
        eterproto::Row back;
        eterproto::DecodeRecord(item, eterproto::Bind(item, *item.binary->FindReadable(layout)), record, back);
        CHECK(back[ColumnOf(item, "material67")].number == itemRow[ColumnOf(item, "material67")].number);
    }

    const auto mobRow = DistinctRow(mob);
    const auto record = Encode(mob, "r292", mobRow);
    CHECK(At<std::uint64_t>(record, 84) == static_cast<std::uint64_t>(mobRow[ColumnOf(mob, "ai_flags")].number));
    CHECK(At<std::int8_t>(record, 129) == mobRow[ColumnOf(mob, "resist_fist")].number);
    CHECK(At<std::int8_t>(record, 137) == mobRow[ColumnOf(mob, "resist_fire")].number);
    CHECK(At<std::int8_t>(record, 136) == mobRow[ColumnOf(mob, "resist_claw")].number);
    CHECK(At<float>(record, 228) == mobRow[ColumnOf(mob, "dam_multiply")].real);
    CHECK(At<std::uint32_t>(record, 248) == mobRow[ColumnOf(mob, "skills[0].vnum")].number);
    CHECK(At<float>(record, 282) == mobRow[ColumnOf(mob, "hit_range")].real);
    CHECK(std::string(reinterpret_cast<const char*>(record.data() + 163)) == mobRow[ColumnOf(mob, "folder")].text);

    // The same row through the smallest layout: fire moves to slot 6 of a shorter resist list (no fist, no claw).
    const auto small = Encode(mob, "r255", mobRow);
    CHECK(At<std::int8_t>(small, 118 + 6) == mobRow[ColumnOf(mob, "resist_fire")].number);
    for (const auto* const layout : { "r255", "r256", "r262", "r266", "r276",
             "r284", "r288", "r292" })
    {
        CAPTURE(layout);
        const auto bytes = Encode(mob, layout, mobRow);
        eterproto::Row back;
        eterproto::DecodeRecord(mob, eterproto::Bind(mob, *mob.binary->FindReadable(layout)), bytes, back);
        CHECK(back[ColumnOf(mob, "resist_fire")].number == mobRow[ColumnOf(mob, "resist_fire")].number);
        CHECK(back[ColumnOf(mob, "dam_multiply")].real == mobRow[ColumnOf(mob, "dam_multiply")].real);
    }
}

TEST_CASE("AI_FLAG bits 32 and up sit in the second AI word of r292")
{
    const auto& mob = Profile("r207").GetProto("mob");
    const auto value = (std::uint64_t{ 1 } << 32) | 1; // AGGR, ELEMENT_BUFF_DARK
    auto row = mob.MakeRow();
    row[ColumnOf(mob, "vnum")].number = 1;
    row[ColumnOf(mob, "ai_flags")].number = static_cast<std::int64_t>(value);
    const auto record = Encode(mob, "r292", row);
    CHECK(At<std::uint32_t>(record, 84) == 1);
    CHECK(At<std::uint32_t>(record, 88) == 1);

    eterproto::Row back;
    eterproto::DecodeRecord(mob, eterproto::Bind(mob, *mob.binary->FindReadable("r292")), record, back);
    CHECK(static_cast<std::uint64_t>(back[ColumnOf(mob, "ai_flags")].number) == value);
    std::string text;
    const auto& column = mob.columns[ColumnOf(mob, "ai_flags")];
    eterproto::FormatFlags(text, *column.tokens, value, column.style);
    CHECK(text == "AGGR,ELEMENT_BUFF_DARK");
}

TEST_CASE("Writing an AI flag above bit 31 to a layout older than r288 is a data error naming the column")
{
    const auto& classic = Profile("r207").GetProto("mob");
    auto row = DistinctRow(classic);
    row[ColumnOf(classic, "ai_flags")].number = static_cast<std::int64_t>(std::uint64_t{ 1 } << 32);
    const auto* const layout = classic.binary->FindReadable("r284");
    std::vector<std::byte> record(layout->size);
    eterproto::Context ctx;
    eterproto::EncodeRecord(classic, eterproto::Bind(classic, *layout), row, record, ctx);
    REQUIRE(ctx.Stopped());
    CHECK(ctx.StopIssue().column == "AI_FLAG");
    CHECK(ctx.StopIssue().message == "value does not fit the 32-bit field");
}

TEST_CASE("Dumper token numbers are pinned")
{
    const auto& schema = Profile("r207");
    const auto find = [&](const char* table, const char* token) { return schema.FindTokens(table)->Find(token); };
    CHECK(find("item_type", "ITEM_PASSIVE") == 38u);
    CHECK(find("item_type", "ITEM_MERCENARY") == 39u);
    CHECK(find("limit_type", "NEWWORLD_LEVEL") == 9u);
    CHECK(find("limit_type", "DURATION") == 10u);
    CHECK(find("ai_flag", "NOATTCHUNJO") == 4u);
    CHECK(find("ai_flag", "NOATTJINNO") == 5u);
    CHECK(find("ai_flag", "ELEMENT_BUFF_ICE") == 28u);
    CHECK(find("ai_flag_ext", "ELEMENT_BUFF_DARK") == 0u);
    CHECK(find("apply_type", "APPLY_ENCHANT_PER_EARTH") == 255u);
    CHECK(schema.FindTokens("apply_type")->Size() == 311);
    CHECK(eterproto::ParseFlags(*schema.FindTokens("ai_flag"), "AGGR,ELEMENT_BUFF_ICE ", ',').bits == ((1ull << 28) | 1));
}

TEST_CASE("Apply type 255 is a real token in tables longer than 255 names")
{
    const auto& item = Profile("r207").GetProto("item");
    const auto& column = item.columns[ColumnOf(item, "applies[0].type")];
    std::string text;
    eterproto::FormatEnum(text, *column.tokens, 255, column.style);
    CHECK(text == "APPLY_ENCHANT_PER_EARTH");
    text.clear();
    eterproto::FormatEnum(text, *column.tokens, 0, column.style);
    CHECK(text == "APPLY_NONE");
    // Short tables keep 255 as the none sentinel.
    const auto& type = item.columns[ColumnOf(item, "type")];
    text.clear();
    eterproto::FormatEnum(text, *type.tokens, 255, type.style);
    CHECK(text == "NONE");
}

namespace {

// A txt row with a valid value in every column: first real token of each table, small numbers otherwise.
std::string TxtRow(const eterproto::Proto& proto, int vnum)
{
    std::string line;
    std::map<std::size_t, std::int64_t> enums;
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
    {
        const auto& column = proto.columns[i];
        if (!column.InText())
            continue;
        if (!line.empty())
            line += '\t';
        switch (column.kind)
        {
        case eterproto::Kind::Text:
            line += "N" + std::to_string(i);
            break;
        case eterproto::Kind::Real:
            line += "1.5";
            break;
        case eterproto::Kind::VnumRange:
            line += std::to_string(vnum) + "~" + std::to_string(vnum + 9);
            break;
        case eterproto::Kind::Enum:
            line += column.tokens->Name(1);
            enums[i] = 1 + column.style.base;
            break;
        case eterproto::Kind::Flags:
            line += column.tokens->Name(0);
            break;
        case eterproto::Kind::SubType:
        {
            const auto* const group = column.subtypes->Group(enums[column.parent] - proto.columns[column.parent].style.base);
            line += group ? group->Name(0) : "0";
            break;
        }
        default:
            line += column.field == "vnum" ? std::to_string(vnum) : column.field == "addon_type" || column.field.starts_with("unk_") ? "0" : std::to_string(i % 100 + 1);
            break;
        }
    }
    return line + "\r\n";
}

std::string RoundTrip(const eterproto::Proto& proto, const std::filesystem::path& dir)
{
    eterproto::WriteFile(dir / proto.txtFile, eterproto::TextHeader(proto) + "\r\n" + TxtRow(proto, 100) + TxtRow(proto, 500));
    eterproto::Context ctx;
    Report report;
    const Paths paths{ dir, &proto };
    auto rows = eterproto::app::LoadText(proto, paths, ctx, report);
    eterproto::app::SaveText(proto, rows, paths, report);
    const auto canonical = *eterproto::ReadFile(dir / proto.txtFile);
    eterproto::app::SaveBin(proto, rows, paths, ctx, report);
    auto back = eterproto::app::LoadBin(proto, paths, ctx);
    eterproto::app::SaveText(proto, back, paths, report);
    CHECK(ctx.Issues().empty());
    for (const auto& issue : ctx.Issues())
        MESSAGE(eterproto::Describe(issue, proto.txtFile));
    return canonical;
}

}

TEST_CASE("r199 and r207 txt -> bin -> txt round trip byte for byte")
{
    for (const auto* const profile : { "r199", "r207" })
        for (const auto* const protoName : { "item", "mob" })
        {
            CAPTURE(profile);
            CAPTURE(protoName);
            const TempDir dir;
            const auto& proto = Profile(profile).GetProto(protoName);
            const auto canonical = RoundTrip(proto, dir.Path());
            CHECK(*eterproto::ReadFile(dir.Path() / proto.txtFile) == canonical);
        }
}

TEST_CASE("r199 writes 199 and 288; r207 writes 207 and 292 with Snappy")
{
    CHECK(Profile("r207").GetProto("item").binary->layout->name == "r207");
    CHECK(Profile("r207").GetProto("mob").binary->layout->name == "r292");
    CHECK(Profile("r199").GetProto("item").binary->layout->name == "r199");
    CHECK(Profile("r199").GetProto("mob").binary->layout->name == "r288");
    CHECK(Profile("r199").GetProto("mob").binary->compress == eterproto::Compression::Snappy);
    CHECK(Profile("r207").GetProto("mob").binary->compress == eterproto::Compression::Snappy);
    CHECK(Profile("r207").GetProto("item").binary->sort);
    CHECK_FALSE(Profile("r207").GetProto("mob").binary->sort);
    CHECK(Profile("r207").GetProto("mob").binary->Readable().size() == 8);
}

TEST_CASE("r207 keeps weight and unk_r292 through the binary")
{
    const TempDir dir;
    const auto& mob = Profile("r207").GetProto("mob");
    auto row = DistinctRow(mob);
    row[ColumnOf(mob, "unk_r292")].number = 77;
    std::vector<eterproto::Row> rows{ row };
    eterproto::Context ctx;
    Report report;
    eterproto::app::SaveBin(mob, rows, Paths{ dir.Path(), &mob }, ctx, report);

    eterproto::Context quiet;
    const auto back = eterproto::app::LoadBin(mob, Paths{ dir.Path(), &mob }, quiet);
    CHECK(quiet.Issues().empty());
    CHECK(back[0][ColumnOf(mob, "unk_r292")].number == 77);
}

TEST_CASE("r207 text fields may fill the whole field; r156 keeps a terminating zero")
{
    const auto& wide = Profile("r207").GetProto("mob");
    auto row = wide.MakeRow();
    row[ColumnOf(wide, "vnum")].number = 1;
    row[ColumnOf(wide, "locale_name")].text = "Grotte_der_Verbannung 9 1"; // 25 characters, as in the real files
    const auto* const layout = wide.binary->FindReadable("r292");
    std::vector<std::byte> record(layout->size);
    eterproto::Context ctx;
    eterproto::EncodeRecord(wide, eterproto::Bind(wide, *layout), row, record, ctx);
    CHECK(ctx.Issues().empty());
    CHECK(std::string(reinterpret_cast<const char*>(record.data() + 29), 25) == "Grotte_der_Verbannung 9 1");
    row[ColumnOf(wide, "locale_name")].text += "X";
    eterproto::Context cut;
    eterproto::EncodeRecord(wide, eterproto::Bind(wide, *layout), row, record, cut);
    REQUIRE(cut.Issues().size() == 1);
    CHECK(cut.Issues()[0].message == "text cut to 25 bytes");

    const auto& standard = Profile("r156").GetProto("mob");
    auto standardRow = standard.MakeRow();
    standardRow[standard.Find("locale_name")].text = "Grotte_der_Verbannung 9 1";
    std::vector<std::byte> standardRecord(standard.binary->layout->size);
    eterproto::Context standardCtx(true);
    eterproto::EncodeRecord(standard, eterproto::Bind(standard, *standard.binary->layout), standardRow, standardRecord, standardCtx);
    REQUIRE(standardCtx.Issues().size() == 1);
    CHECK(standardCtx.Issues()[0].message == "text cut to 24 bytes");
}

namespace {

std::vector<eterproto::Row> TxtRows(const eterproto::Proto& proto, const std::filesystem::path& dir)
{
    eterproto::WriteFile(dir / proto.txtFile, eterproto::TextHeader(proto) + "\r\n" + TxtRow(proto, 100) + TxtRow(proto, 500));
    eterproto::Context ctx;
    Report report;
    auto rows = eterproto::app::LoadText(proto, Paths{ dir, &proto }, ctx, report);
    REQUIRE(ctx.Issues().empty());
    return rows;
}

}

TEST_CASE("r156 txt migrates to r207 with every token mapped")
{
    for (const auto* const protoName : { "item", "mob" })
    {
        CAPTURE(protoName);
        const TempDir dir;
        const auto rows = TxtRows(Profile("r156").GetProto(protoName), dir.Path());
        eterproto::Context ctx;
        std::vector<std::string> notes;
        eterproto::app::MigrateRows(Profile("r156").GetProto(protoName), Profile("r207").GetProto(protoName), rows, ctx,
            "r207", &notes);
        for (const auto& issue : ctx.Issues())
            MESSAGE(eterproto::Describe(issue, protoName));
        CHECK_FALSE(ctx.Stopped());
        CHECK_FALSE(notes.empty()); // the columns only r207 has start empty
    }
}

TEST_CASE("Migrating r207 flags to r156 never turns them into other r156 flags")
{
    const auto& wide = Profile("r207").GetProto("mob");
    const auto& standard = Profile("r156").GetProto("mob");
    auto row = wide.MakeRow();
    row[wide.Find("vnum")].number = 1;
    const auto& races = *wide.columns[wide.Find("race_flags")].tokens;
    row[wide.Find("race_flags")].number = static_cast<std::int64_t>((1ull << *races.Find("HIDE")) | (1ull << *races.Find("ANIMAL")));
    eterproto::Context ctx(true);
    const auto rows = eterproto::app::MigrateRows(wide, standard, { row }, ctx, "r156");
    const auto& standardRaces = *standard.columns[standard.Find("race_flags")].tokens;
    // ANIMAL maps by name; HIDE is bit 10, which is TREE in r156: dropped, not turned into TREE.
    CHECK(static_cast<std::uint64_t>(rows[0][standard.Find("race_flags")].number) == (1ull << *standardRaces.Find("ANIMAL")));
    REQUIRE(ctx.Issues().size() == 1);
    CHECK(ctx.Issues()[0].message == "has no flag in r156; dropped (bit 10 is TREE there)");
}
