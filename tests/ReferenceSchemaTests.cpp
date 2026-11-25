#include <doctest/doctest.h>
#include <eterproto/Binary.h>
#include <eterproto/File.h>
#include <eterproto/Json.h>
#include <eterproto/Schema.h>

#include "EditTable.h"
#include "Gen.h"
#include "Profiles.h"

#include <algorithm>
#include <filesystem>
#include <vector>

namespace {

const eterproto::Schema& Reference()
{
    static const auto schema = eterproto::Schema::LoadFile(ETERPROTO_REFERENCE_SCHEMA);
    return schema;
}

const eterproto::Schema& ServerKit()
{
    static const auto schema = eterproto::app::LoadProfileSchema(ETERPROTO_SERVER_KIT_SCHEMA, {});
    return schema;
}

std::size_t ColumnLabeled(const eterproto::Proto& proto, std::string_view label)
{
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
        if (proto.columns[i].label == label)
            return i;
    FAIL("no column " << label);
    return 0;
}

}

TEST_CASE("Reference layouts match the tree's structs")
{
    const auto& schema = Reference();
    const auto& item = schema.GetProto("item");
    const auto& mob = schema.GetProto("mob");
    CHECK(item.binary->layout->size == 156);
    REQUIRE(item.binary->readAlso.size() == 2);
    CHECK(item.binary->layout->name == "r156");
    CHECK(item.binary->readAlso[0]->name == "r152");
    CHECK(item.binary->readAlso[0]->size == 152);
    CHECK(item.binary->readAlso[1]->size == 158);
    CHECK(mob.binary->layout->size == 255);
    REQUIRE(mob.binary->readAlso.size() == 6);
    CHECK(mob.binary->readAlso[0]->size == 235);
    CHECK(mob.binary->readAlso[5]->size == 276);
}

TEST_CASE("The db server kit profile is r156 plus the server structs")
{
    const auto& schema = ServerKit();
    const auto& item = schema.GetProto("item");
    const auto& mob = schema.GetProto("mob");
    CHECK(item.binary->layout->name == "r156");
    CHECK(mob.binary->layout->name == "r255");
    REQUIRE(item.server);
    REQUIRE(mob.server);
    CHECK(item.server->size == 160);
    CHECK(mob.server->size == 255);
    CHECK(item.server->Find("limits[1].value")->cpp == "aLimits[1].lValue");
    CHECK(mob.server->Find("skills[4].vnum")->cpp == "Skills[4].dwVnum");
    CHECK(mob.server->Find("mount_capacity")->cpp.empty());
    CHECK(mob.server->Find("mob_color")->cpp.empty());
    // A field only the server has is limited by the server struct; the rest by the client one.
    CHECK(eterproto::app::LeafRange(item, ColumnLabeled(item, "ATTU_ADDON"))->max == 32767);
    CHECK(eterproto::app::LeafRange(item, ColumnLabeled(item, "SIZE"))->max == 255);
    const auto& reference = Reference().GetProto("item");
    CHECK(item.columns.size() == reference.columns.size() + 2);   // the two limit indexes the server fills
    CHECK(item.rules.size() == 7);
}

TEST_CASE("Reference tokens are the server tables")
{
    const auto& schema = Reference();
    CHECK(schema.FindTokens("item_type")->Size() == 41);
    CHECK(schema.FindTokens("item_type")->Find("ITEM_ALCHEMY") == 40u);
    CHECK(schema.FindTokens("apply_type")->Size() == 119);
    CHECK(schema.FindTokens("apply_type")->Find("APPLY_MOUNT") == 118u);
    CHECK(schema.FindTokens("ai_flag")->Find("NOATTCHUNJO") == 4u);
    CHECK_FALSE(schema.FindTokens("mob_type")->Find("PET"));
}

TEST_CASE("Tokens the real txt uses sit at the tree's bits, unknown ones past the highest used bit")
{
    const auto& schema = Reference();
    const auto bit = [&](const char* table, const char* token) { return schema.FindTokens(table)->Find(token); };
    CHECK(bit("anti_flag", "ANTI_CHANGELOOK") == 21u);
    CHECK(bit("anti_flag", "ANTI_MAIL") == 28u);
    CHECK(bit("anti_flag", "ANTI_RT_REMOVE") == 29u);
    CHECK(bit("ai_flag", "HEALER") == 12u);
    CHECK(bit("ai_flag", "REFLECT") == 15u);
    CHECK(bit("ai_flag", "FALL") == 16u);
    CHECK(bit("ai_flag", "TIMEVIT") == 21u);
    CHECK(bit("ai_flag", "ELEMENT_BUFF_NONE") == 22u);
    CHECK(bit("ai_flag", "ELEMENT_BUFF_EARTH") == 27u);
    CHECK(bit("race_flag", "SUNGMAHEE") == 18u);
    CHECK(bit("immune_flag", "REFLECT") == 6u);
    CHECK(bit("immune_flag", "UNK_IMMUNE_FLAG4") == 7u);
    CHECK(bit("immune_flag", "UNK_IMMUNE_FLAG8") == 11u);
    CHECK(schema.FindSubTypes("item_subtype")->Group(40)->Size() == 11);
    CHECK(schema.FindSubTypes("item_subtype")->Group(3)->Find("USE_CHANGE_ATTRIBUTE_PLUS") == 34u);
}

namespace {

// Resist slot i holds 10 + i; returns the decoded value of the RESIST_<name> column.
std::int64_t ResistRead(const char* layoutName, std::size_t size, std::string_view label, std::size_t first = 119)
{
    const auto& mob = Reference().GetProto("mob");
    const auto* const layout = Reference().FindLayout(layoutName);
    REQUIRE(layout);
    REQUIRE(layout->size == size);
    std::vector<std::byte> record(size);
    for (std::size_t i = 0; i < 14; ++i)
        record[first + i] = static_cast<std::byte>(10 + i);
    eterproto::Row row;
    eterproto::DecodeRecord(mob, eterproto::Bind(mob, *layout), record, row);
    return row[ColumnLabeled(mob, label)].number;
}

}

TEST_CASE("Alternate mob layouts read resists by meaning, not by slot")
{
    CHECK(ResistRead("r262", 262, "RESIST_SWORD") == 10);
    CHECK(ResistRead("r262", 262, "RESIST_BOW") == 15);
    CHECK(ResistRead("r262", 262, "RESIST_FIRE") == 17); // slot 6 is CLAW in r262
    CHECK(ResistRead("r262", 262, "RESIST_POISON") == 21);
    CHECK(ResistRead("r263", 263, "RESIST_FIRE") == 17);
    CHECK(ResistRead("r275", 275, "RESIST_FIRE") == 17);
    CHECK(ResistRead("r276", 276, "RESIST_SWORD") == 11); // FIST 0, as in r284 and later; CLAW 7
    CHECK(ResistRead("r276", 276, "RESIST_FIRE") == 18);
    CHECK(ResistRead("r276", 276, "RESIST_POISON") == 22);
    CHECK(ResistRead("r256", 256, "RESIST_FIRE", 118) == 16); // BLEEDING is appended, no level_pct
    CHECK(ResistRead("r256", 256, "RESIST_POISON", 118) == 20);
}

TEST_CASE("The mob server header still stores resists through cResists")
{
    const auto& schema = ServerKit();
    const auto& mob = schema.GetProto("mob");
    eterproto::app::GenOptions options;
    options.proto = "mob";
    options.structName = "MobServer";
    options.bind = "TMobTable";
    const auto header = eterproto::app::GenerateHeader(schema, options);
    CHECK(header.find("eterproto::Store(t.cResists[6], row[" + std::to_string(ColumnLabeled(mob, "RESIST_FIRE")) + "].number, ctx, \"RESIST_FIRE\");")
          != std::string::npos);
    CHECK(header.find("eterproto::Store(t.cResists[0], row[" + std::to_string(ColumnLabeled(mob, "RESIST_SWORD")) + "].number, ctx, \"RESIST_SWORD\");")
          != std::string::npos);
}

TEST_CASE("Reference columns follow the real txt headers")
{
    const auto& schema = Reference();
    const auto& item = schema.GetProto("item");
    const auto& mob = schema.GetProto("mob");
    std::size_t itemTxt = 0;
    for (const auto& column : item.columns)
        itemTxt += column.InText() ? 1 : 0;
    std::size_t mobTxt = 0;
    for (const auto& column : mob.columns)
        mobTxt += column.InText() ? 1 : 0;
    CHECK(itemTxt == 33);
    CHECK(mobTxt == 71);
    CHECK(item.columns[item.Find("anti_flags")].sql == "antiflag");
    CHECK(mob.columns[mob.Find("race_flags")].sql == "setRaceFlag");
    CHECK(mob.columns[mob.Find("str")].label == "ST");
    CHECK(item.rules.size() == 3);   // the four "server" rules are in the server kit profile
}

namespace {

// Keys the authoring schema (eterproto.schema.json) lists for one of its object definitions.
std::vector<std::string> AllowedKeys(const eterproto::Json& objectSchema)
{
    std::vector<std::string> keys;
    if (const auto* const properties = objectSchema.Find("properties"))
        for (const auto& [key, value] : properties->Members())
            keys.push_back(key);
    return keys;
}

void CheckKeys(const eterproto::Json& object, const std::vector<std::string>& allowed, const std::string& where)
{
    for (const auto& [key, value] : object.Members())
    {
        if (key.starts_with("$") || key.starts_with("_"))
            continue;
        INFO(where << "." << key);
        CHECK(std::find(allowed.begin(), allowed.end(), key) != allowed.end());
    }
}

}

TEST_CASE("Shipped profiles only use keys the authoring schema allows")
{
    const auto dir = std::filesystem::path(ETERPROTO_REFERENCE_SCHEMA).parent_path();
    const auto authoring = eterproto::Json::Parse(*eterproto::ReadFile(dir / "eterproto.schema.json"));
    const auto& definitions = *authoring.Find("definitions");
    const auto top = AllowedKeys(authoring);
    const auto proto = AllowedKeys(*definitions.Find("proto"));
    const auto binary = AllowedKeys(*definitions.Find("binary"));
    const auto column = AllowedKeys(*definitions.Find("column"));
    for (const auto* const name : { "r156", "r207", "r199", "r207", "r199" })
    {
        CAPTURE(name);
        const auto profile = eterproto::Json::Parse(*eterproto::ReadFile(dir / (std::string(name) + ".json")));
        CheckKeys(profile, top, name);
        const auto* const protos = profile.Find("protos");
        REQUIRE(protos);
        for (const auto& [protoName, value] : protos->Members())
        {
            CheckKeys(value, proto, protoName);
            if (const auto* const binarySection = value.Find("binary"))
                CheckKeys(*binarySection, binary, protoName + ".binary");
            if (const auto* const columns = value.Find("columns"))
                for (const auto& each : columns->Items())
                    CheckKeys(each, column, protoName + ".columns");
        }
    }
    // An extension document needs no protos; a full schema does.
    CHECK(authoring.Find("required")->Items().size() == 1);
    CHECK(authoring.Find("required")->Items()[0].String() == "eterproto");
}
