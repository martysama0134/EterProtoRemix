#include "Import.h"

#include <eterproto/Json.h>

#include <stdexcept>
#include <string>
#include <vector>

namespace eterproto::app {
namespace {

enum class TableKind
{
    Enum,
    Flags,
    SubType,
};

struct Mapping
{
    std::string_view section;
    std::string_view key;
    std::string_view table;
    TableKind kind;
};

constexpr Mapping kMappings[] = {
    { "item", "types", "item_type", TableKind::Enum },
    { "item", "subTypes", "item_subtype", TableKind::SubType },
    { "item", "antiFlags", "anti_flag", TableKind::Flags },
    { "item", "flags", "item_flag", TableKind::Flags },
    { "item", "wearFlags", "wear_flag", TableKind::Flags },
    { "item", "immuneFlags", "item_immune", TableKind::Flags },
    { "item", "limitTypes", "limit_type", TableKind::Enum },
    { "item", "applyTypes", "apply_type", TableKind::Enum },
    { "mob", "ranks", "mob_rank", TableKind::Enum },
    { "mob", "types", "mob_type", TableKind::Enum },
    { "mob", "battleTypes", "battle_type", TableKind::Enum },
    { "mob", "sizes", "mob_size", TableKind::Enum },
    { "mob", "aiFlags", "ai_flag", TableKind::Flags },
    { "mob", "raceFlags", "race_flag", TableKind::Flags },
    { "mob", "immuneFlags", "immune_flag", TableKind::Flags },
};

void AppendQuoted(std::string& out, std::string_view text)
{
    out += '"';
    for (const auto c : text)
    {
        if (c == '"' || c == '\\')
            out += '\\';
        out += c;
    }
    out += '"';
}

void AppendList(std::string& out, const Json& list, const std::string& path)
{
    if (!list.IsArray())
        throw std::runtime_error(path + ": expected a list of names");
    out += '[';
    for (std::size_t i = 0; i < list.Items().size(); ++i)
    {
        if (!list.Items()[i].IsString())
            throw std::runtime_error(path + ": expected a list of names");
        if (i)
            out += ", ";
        AppendQuoted(out, list.Items()[i].String());
    }
    out += ']';
}

const Mapping* FindMapping(std::string_view section, std::string_view key)
{
    for (const auto& mapping : kMappings)
        if (mapping.section == section && mapping.key == key)
            return &mapping;
    return nullptr;
}

}

std::string ImportDumpProto(std::string_view json)
{
    const auto root = Json::Parse(json);
    if (!root.IsObject())
        throw std::runtime_error("DumpProto.json: expected an object with \"item\" and \"mob\"");

    std::string out = "{\n";
    auto first = true;
    for (const auto& [section, body] : root.Members())
    {
        if (section != "item" && section != "mob")
            throw std::runtime_error("DumpProto.json: unknown section \"" + section + "\" (item, mob)");
        if (!body.IsObject())
            throw std::runtime_error("DumpProto.json: \"" + section + "\" must be an object");
        for (const auto& [key, value] : body.Members())
        {
            const auto path = section + "." + key;
            const auto* const mapping = FindMapping(section, key);
            if (!mapping)
                throw std::runtime_error("DumpProto.json: unknown key \"" + path + "\"");
            if (!first)
                out += ",\n";
            first = false;
            out += "  ";
            AppendQuoted(out, mapping->table);
            out += ": ";
            switch (mapping->kind)
            {
            case TableKind::Enum:
                AppendList(out, value, path);
                break;
            case TableKind::Flags:
                out += "{ \"flags\": ";
                AppendList(out, value, path);
                out += " }";
                break;
            case TableKind::SubType:
                if (!value.IsObject())
                    throw std::runtime_error(path + ": expected an object keyed by type number");
                out += "{ \"parent\": \"item_type\"";
                for (const auto& [parent, list] : value.Members())
                {
                    out += ", ";
                    AppendQuoted(out, parent);
                    out += ": ";
                    AppendList(out, list, path + "." + parent);
                }
                out += " }";
                break;
            }
        }
    }
    out += "\n}\n";
    return out;
}

}
