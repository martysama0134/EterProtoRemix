#pragma once

#include "File.h"
#include "Json.h"
#include "Model.h"
#include "Rules.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eterproto {

namespace detail {

inline void CheckKeys(const Json& object, const std::string& path, std::initializer_list<std::string_view> known)
{
    for (const auto& member : object.Members())
        if (!IgnoredKey(member.first) && std::find(known.begin(), known.end(), member.first) == known.end())
            SchemaFail(JoinPath(path, member.first), "unknown key");
}

inline const Json& ExpectObject(const Json& json, const std::string& path)
{
    if (!json.IsObject())
        SchemaFail(path, "expected an object");
    return json;
}

inline const std::string& ExpectString(const Json& json, const std::string& path)
{
    if (!json.IsString())
        SchemaFail(path, "expected a string");
    return json.String();
}

inline std::int64_t ExpectInteger(const Json& json, const std::string& path)
{
    if (!json.IsInteger())
        SchemaFail(path, "expected an integer");
    return json.Integer();
}

inline std::vector<std::string> StringList(const Json& json, const std::string& path)
{
    if (!json.IsArray())
        SchemaFail(path, "expected a list of strings");
    std::vector<std::string> list;
    for (std::size_t i = 0; i < json.Items().size(); ++i)
        list.push_back(ExpectString(json.Items()[i], IndexPath(path, i)));
    return list;
}

inline const Json& Require(const Json& object, std::string_view key, const std::string& path)
{
    const auto* const value = object.Find(key);
    if (!value)
        SchemaFail(path, "missing \"" + std::string(key) + "\"");
    return *value;
}

inline std::string OptionalString(const Json& object, std::string_view key, const std::string& path, std::string fallback)
{
    const auto* const value = object.Find(key);
    return value ? ExpectString(*value, JoinPath(path, key)) : std::move(fallback);
}

inline bool OptionalBool(const Json& object, std::string_view key, const std::string& path, bool fallback)
{
    const auto* const value = object.Find(key);
    if (!value)
        return fallback;
    if (!value->IsBool())
        SchemaFail(JoinPath(path, key), "expected true or false");
    return value->Bool();
}

inline bool IsSqlName(std::string_view name)
{
    return !name.empty() && name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == std::string_view::npos;
}

inline std::string Lowercase(std::string_view text)
{
    std::string lower(text);
    for (auto& c : lower)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return lower;
}

inline const char* KindName(Kind kind)
{
    switch (kind)
    {
    case Kind::Number: return "number";
    case Kind::Real: return "real";
    case Kind::Text: return "text";
    case Kind::Enum: return "enum";
    case Kind::Flags: return "flags";
    case Kind::SubType: return "subtype";
    case Kind::VnumRange: return "vnum_range";
    case Kind::LocaleName: return "locale_name";
    }
    return "number";
}

inline Kind ParseKind(const std::string& text, const std::string& path)
{
    for (const auto kind : { Kind::Number, Kind::Real, Kind::Text, Kind::Enum, Kind::Flags, Kind::SubType, Kind::VnumRange, Kind::LocaleName })
        if (text == KindName(kind))
            return kind;
    SchemaFail(path, "unknown kind \"" + text + "\" (number, real, text, enum, flags, subtype, vnum_range, locale_name)");
}

}

class Schema
{
public:
    static Schema Load(const Json& json);
    static Schema Parse(std::string_view text);
    static Schema LoadFile(const std::filesystem::path& path);
    static Schema FromParts(std::span<const std::string_view> parts);

    Schema(Schema&&) = default;
    Schema& operator=(Schema&&) = default;
    Schema(const Schema&) = delete;
    Schema& operator=(const Schema&) = delete;

    const std::vector<Proto>& Protos() const noexcept { return protos_; }
    const std::map<std::string, TokenTable, std::less<>>& Tokens() const noexcept { return tokens_; }
    const std::map<std::string, Layout, std::less<>>& Layouts() const noexcept { return layouts_; }

    const Proto* FindProto(std::string_view name) const
    {
        for (const auto& proto : protos_)
            if (proto.name == name)
                return &proto;
        return nullptr;
    }

    // A workspace's "country_names" (eterproto.json) over the profile's; empty keeps the profile's.
    void SetCountryNames(std::string_view proto, std::string file)
    {
        for (auto& candidate : protos_)
            if (candidate.name == proto && !file.empty())
                candidate.countryNamesFile = std::move(file);
    }

    const Proto& GetProto(std::string_view name) const
    {
        const auto* const proto = FindProto(name);
        if (!proto)
            throw SchemaError("no proto \"" + std::string(name) + "\" in the schema");
        return *proto;
    }

    const Layout* FindLayout(std::string_view name) const
    {
        const auto it = layouts_.find(name);
        return it == layouts_.end() ? nullptr : &it->second;
    }

    const TokenTable* FindTokens(std::string_view name) const
    {
        const auto it = tokens_.find(name);
        return it == tokens_.end() ? nullptr : &it->second;
    }

    const SubTypeTable* FindSubTypes(std::string_view name) const
    {
        const auto it = subtypes_.find(name);
        return it == subtypes_.end() ? nullptr : &it->second;
    }

private:
    class Loader;

    Schema() = default;

    static Schema ParseNamed(std::string_view text, const std::string& label);

    std::map<std::string, TokenTable, std::less<>> tokens_;
    std::map<std::string, SubTypeTable, std::less<>> subtypes_;
    std::map<std::string, Layout, std::less<>> layouts_;
    std::vector<Proto> protos_;
};

class Schema::Loader
{
public:
    explicit Loader(Schema& schema)
        : schema_(schema)
    {
    }

    void Load(const Json& root)
    {
        if (!root.IsObject())
            detail::SchemaFail("schema", "expected an object");
        detail::CheckKeys(root, "", { "eterproto", "label", "description", "extends", "tokens", "structs", "protos" });
        // Profiles resolve "extends" before the schema is built (app/Profiles); a bare schema load cannot.
        if (root.Find("extends"))
            detail::SchemaFail("extends", "a schema that extends another must be loaded as a profile");
        const auto* const version = root.Find("eterproto");
        if (!version || !version->IsInteger() || version->Integer() != 1)
            detail::SchemaFail("eterproto", "expected 1 (the schema format version)");
        if (const auto* tokens = root.Find("tokens"))
            LoadTokens(*tokens);
        if (const auto* structs = root.Find("structs"))
            LoadStructs(*structs);
        LoadProtos(detail::Require(root, "protos", "schema"));
    }

private:
    struct ScalarInfo
    {
        std::string_view name;
        Scalar scalar;
        std::size_t size;
    };

    static constexpr ScalarInfo kScalars[] = {
        { "u8", Scalar::U8, 1 }, { "u16", Scalar::U16, 2 }, { "u32", Scalar::U32, 4 }, { "u64", Scalar::U64, 8 },
        { "i8", Scalar::I8, 1 }, { "i16", Scalar::I16, 2 }, { "i32", Scalar::I32, 4 }, { "i64", Scalar::I64, 8 },
        { "f32", Scalar::F32, 4 }, { "f64", Scalar::F64, 8 },
    };

    struct TypeSpec
    {
        std::string base;
        std::size_t charSize = 0;
        std::size_t count = 0;
    };

    static const ScalarInfo* FindScalar(std::string_view name)
    {
        for (const auto& scalar : kScalars)
            if (scalar.name == name)
                return &scalar;
        return nullptr;
    }

    void LoadTokens(const Json& tokens)
    {
        detail::ExpectObject(tokens, "tokens");
        std::vector<std::pair<std::string, const Json*>> subtypes;
        for (const auto& [name, value] : tokens.Members())
        {
            if (detail::IgnoredKey(name))
                continue;
            const auto path = detail::JoinPath("tokens", name);
            if (value.IsArray())
                schema_.tokens_.emplace(name, TokenTable(detail::StringList(value, path)));
            else if (value.IsObject() && value.Find("flags"))
            {
                detail::CheckKeys(value, path, { "flags" });
                auto names = detail::StringList(*value.Find("flags"), detail::JoinPath(path, "flags"));
                if (names.size() > 64)
                    detail::SchemaFail(path, "a flag table holds at most 64 names");
                schema_.tokens_.emplace(name, TokenTable(std::move(names), true));
            }
            else if (value.IsObject() && value.Find("parent"))
                subtypes.emplace_back(name, &value);
            else
                detail::SchemaFail(path, "expected a list, {\"flags\": [...]} or {\"parent\": ...}");
        }
        for (const auto& [name, json] : subtypes)
            LoadSubTypes(name, *json);
    }

    void LoadSubTypes(const std::string& name, const Json& json)
    {
        const auto path = detail::JoinPath("tokens", name);
        const auto parentPath = detail::JoinPath(path, "parent");
        const auto& parentName = detail::ExpectString(*json.Find("parent"), parentPath);
        const auto parent = schema_.tokens_.find(parentName);
        if (parent == schema_.tokens_.end() || parent->second.IsFlags())
            detail::SchemaFail(parentPath, "\"" + parentName + "\" is not an enum token table");

        std::map<std::int64_t, TokenTable> groups;
        for (const auto& [key, value] : json.Members())
        {
            if (key == "parent" || detail::IgnoredKey(key))
                continue;
            const auto groupPath = detail::JoinPath(path, key);
            std::int64_t parentValue = 0;
            if (const auto number = ParseInteger(key))
                parentValue = *number;
            else if (const auto index = parent->second.Find(key))
                parentValue = static_cast<std::int64_t>(*index);
            else
                detail::SchemaFail(groupPath, "\"" + key + "\" is neither a number nor a token of " + parentName);
            if (!groups.emplace(parentValue, TokenTable(detail::StringList(value, groupPath))).second)
                detail::SchemaFail(groupPath, "a second list for the same parent value");
        }
        schema_.subtypes_.emplace(name, SubTypeTable(&parent->second, std::move(groups)));
    }

    void LoadStructs(const Json& structs)
    {
        detail::ExpectObject(structs, "structs");
        structs_ = &structs;
        for (const auto& member : structs.Members())
            if (!detail::IgnoredKey(member.first))
                Resolve(member.first, "structs");
    }

    static std::size_t ParseCount(std::string_view digits, const std::string& path)
    {
        const auto value = ParseInteger(digits);
        if (!value || *value <= 0 || digits.find_first_not_of("0123456789") != std::string_view::npos)
            detail::SchemaFail(path, "bad array size \"" + std::string(digits) + "\"");
        return static_cast<std::size_t>(*value);
    }

    static TypeSpec ParseType(std::string_view text, const std::string& path)
    {
        TypeSpec spec;
        auto rest = text;
        if (rest.starts_with("char["))
        {
            const auto close = rest.find(']');
            if (close == std::string_view::npos)
                detail::SchemaFail(path, "bad type \"" + std::string(text) + "\"");
            spec.base = "char";
            spec.charSize = ParseCount(rest.substr(5, close - 5), path);
            rest = rest.substr(close + 1);
        }
        else
        {
            const auto open = rest.find('[');
            spec.base = std::string(rest.substr(0, open));
            rest = open == std::string_view::npos ? std::string_view{} : rest.substr(open);
        }
        if (spec.base.empty())
            detail::SchemaFail(path, "bad type \"" + std::string(text) + "\"");
        if (!rest.empty())
        {
            if (rest.size() < 3 || rest.front() != '[' || rest.back() != ']')
                detail::SchemaFail(path, "bad type \"" + std::string(text) + "\"");
            spec.count = ParseCount(rest.substr(1, rest.size() - 2), path);
        }
        return spec;
    }

    void AppendField(Layout& layout, const std::string& name, const std::string& cpp, const TypeSpec& spec, const std::string& path)
    {
        const auto copies = spec.count == 0 ? std::size_t{ 1 } : spec.count;
        for (std::size_t i = 0; i < copies; ++i)
        {
            const auto suffix = spec.count == 0 ? std::string{} : "[" + std::to_string(i) + "]";
            const auto leafPath = name + suffix;
            const auto leafCpp = cpp.empty() ? std::string{} : cpp + suffix;
            if (spec.base == "char")
            {
                layout.leaves.push_back({ leafPath, leafCpp, Scalar::Char, layout.size, spec.charSize });
                layout.size += spec.charSize;
                continue;
            }
            if (const auto* const scalar = FindScalar(spec.base))
            {
                layout.leaves.push_back({ leafPath, leafCpp, scalar->scalar, layout.size, scalar->size });
                layout.size += scalar->size;
                continue;
            }
            const auto& nested = Resolve(spec.base, path);
            for (const auto& leaf : nested.leaves)
            {
                const auto nestedCpp = leafCpp.empty() || leaf.cpp.empty() ? std::string{} : leafCpp + "." + leaf.cpp;
                layout.leaves.push_back({ leafPath + "." + leaf.path, nestedCpp, leaf.scalar, layout.size + leaf.offset, leaf.size });
            }
            layout.size += nested.size;
        }
    }

    const Layout& Resolve(const std::string& name, const std::string& fromPath)
    {
        if (const auto it = schema_.layouts_.find(name); it != schema_.layouts_.end())
            return it->second;
        const auto* const json = structs_ && !detail::IgnoredKey(name) ? structs_->Find(name) : nullptr;
        if (!json)
            detail::SchemaFail(fromPath, "unknown type \"" + name + "\"");
        if (std::find(resolving_.begin(), resolving_.end(), name) != resolving_.end())
            detail::SchemaFail(fromPath, "struct \"" + name + "\" contains itself");
        resolving_.push_back(name);

        const auto path = detail::JoinPath("structs", name);
        detail::ExpectObject(*json, path);
        detail::CheckKeys(*json, path, { "size", "label", "fields" });
        const auto fieldsPath = detail::JoinPath(path, "fields");
        const auto* const fields = json->Find("fields");
        if (!fields || !fields->IsArray() || fields->Items().empty())
            detail::SchemaFail(fieldsPath, "expected a non-empty list of [name, type] or [name, type, cpp]");

        Layout layout;
        layout.name = name;
        layout.label = detail::OptionalString(*json, "label", path, "");
        std::vector<std::string> names;
        for (std::size_t i = 0; i < fields->Items().size(); ++i)
        {
            const auto fieldPath = detail::IndexPath(fieldsPath, i);
            const auto& field = fields->Items()[i];
            if (!field.IsArray() || field.Items().size() < 2 || field.Items().size() > 3)
                detail::SchemaFail(fieldPath, "expected [name, type] or [name, type, cpp]");
            const auto& fieldName = detail::ExpectString(field.Items()[0], fieldPath);
            const auto& typeText = detail::ExpectString(field.Items()[1], fieldPath);
            const auto cpp = field.Items().size() == 3 ? detail::ExpectString(field.Items()[2], fieldPath) : std::string{};
            if (fieldName.empty() || fieldName.find_first_of(".[]") != std::string::npos)
                detail::SchemaFail(fieldPath, "a field name cannot be empty or contain . [ ]");
            if (std::find(names.begin(), names.end(), fieldName) != names.end())
                detail::SchemaFail(fieldPath, "duplicate field \"" + fieldName + "\"");
            names.push_back(fieldName);
            AppendField(layout, fieldName, cpp, ParseType(typeText, fieldPath), fieldPath);
        }

        if (const auto* const size = json->Find("size"))
        {
            const auto declared = detail::ExpectInteger(*size, detail::JoinPath(path, "size"));
            if (declared < 0 || static_cast<std::size_t>(declared) != layout.size)
                detail::SchemaFail(detail::JoinPath(path, "size"), "size is " + std::to_string(declared) + " but the fields add up to " + std::to_string(layout.size));
        }
        resolving_.pop_back();
        return schema_.layouts_.emplace(name, std::move(layout)).first->second;
    }

    static TokenStyle LoadStyle(const Json* json, const std::string& path)
    {
        TokenStyle style;
        if (!json)
            return style;
        detail::ExpectObject(*json, path);
        detail::CheckKeys(*json, path, { "none", "join", "base" });
        style.none = detail::OptionalString(*json, "none", path, "");
        style.join = detail::OptionalString(*json, "join", path, ",");
        if (const auto* const base = json->Find("base"))
            style.base = static_cast<int>(detail::ExpectInteger(*base, detail::JoinPath(path, "base")));
        return style;
    }

    Column LoadColumn(const Proto& proto, const Json& json, const TokenStyle& style, const std::string& path)
    {
        detail::ExpectObject(json, path);
        detail::CheckKeys(json, path, { "txt", "kind", "field", "range", "tokens", "parent", "required", "none", "join", "base", "sql", "sql_range", "sql_set", "unbound", "group" });

        Column column;
        const auto* const txt = json.Find("txt");
        if (!txt)
            detail::SchemaFail(path, "missing \"txt\" (use null for a column that is not in the txt file)");
        if (!txt->IsNull())
            column.label = detail::ExpectString(*txt, detail::JoinPath(path, "txt"));
        column.kind = detail::ParseKind(detail::OptionalString(json, "kind", path, "number"), detail::JoinPath(path, "kind"));
        if (column.kind == Kind::LocaleName && column.InText())
            detail::SchemaFail(detail::JoinPath(path, "txt"), "a locale_name column comes from the names file; set txt to null");

        column.field = detail::OptionalString(json, "field", path, column.kind == Kind::LocaleName ? std::string("locale_name") : detail::Lowercase(column.label));
        if (column.field.empty())
            detail::SchemaFail(path, "a column without txt needs a \"field\"");
        if (proto.Find(column.field) != kNoColumn)
            detail::SchemaFail(detail::JoinPath(path, "field"), "duplicate column field \"" + column.field + "\"");

        const auto allowOnly = [&](std::string_view key, std::initializer_list<Kind> kinds) {
            if (json.Find(key) && std::find(kinds.begin(), kinds.end(), column.kind) == kinds.end())
                detail::SchemaFail(detail::JoinPath(path, key), std::string("not used by kind \"") + detail::KindName(column.kind) + "\"");
        };
        allowOnly("tokens", { Kind::Enum, Kind::Flags, Kind::SubType });
        allowOnly("parent", { Kind::SubType });
        allowOnly("range", { Kind::VnumRange });
        allowOnly("sql_range", { Kind::VnumRange });

        column.style = style;
        if (json.Find("none"))
            column.style.none = detail::OptionalString(json, "none", path, "");
        if (json.Find("join"))
            column.style.join = detail::OptionalString(json, "join", path, ",");
        if (const auto* const base = json.Find("base"))
            column.style.base = static_cast<int>(detail::ExpectInteger(*base, detail::JoinPath(path, "base")));
        column.required = detail::OptionalBool(json, "required", path, false);
        column.group = detail::OptionalString(json, "group", path, "");

        const auto tokensPath = detail::JoinPath(path, "tokens");
        switch (column.kind)
        {
        case Kind::Enum:
        case Kind::Flags:
        {
            const auto& name = detail::ExpectString(detail::Require(json, "tokens", path), tokensPath);
            const auto it = schema_.tokens_.find(name);
            if (it == schema_.tokens_.end())
                detail::SchemaFail(tokensPath, "unknown token table \"" + name + "\"");
            if (it->second.IsFlags() != (column.kind == Kind::Flags))
                detail::SchemaFail(tokensPath, column.kind == Kind::Flags ? "\"" + name + "\" is not a flag table" : "\"" + name + "\" is a flag table; use kind \"flags\"");
            column.tokens = &it->second;
            break;
        }
        case Kind::SubType:
        {
            const auto& name = detail::ExpectString(detail::Require(json, "tokens", path), tokensPath);
            const auto it = schema_.subtypes_.find(name);
            if (it == schema_.subtypes_.end())
                detail::SchemaFail(tokensPath, "unknown subtype table \"" + name + "\"");
            column.subtypes = &it->second;
            if (const auto* const parent = json.Find("parent"))
            {
                const auto parentPath = detail::JoinPath(path, "parent");
                const auto& field = detail::ExpectString(*parent, parentPath);
                const auto index = proto.Find(field);
                if (index == kNoColumn || proto.columns[index].kind != Kind::Enum)
                    detail::SchemaFail(parentPath, "\"" + field + "\" is not an earlier enum column");
                column.parent = index;
            }
            else
            {
                for (std::size_t i = 0; i < proto.columns.size() && column.parent == kNoColumn; ++i)
                    if (proto.columns[i].kind == Kind::Enum && proto.columns[i].tokens == column.subtypes->Parent())
                        column.parent = i;
                if (column.parent == kNoColumn)
                    detail::SchemaFail(path, "no earlier enum column uses the parent table of \"" + name + "\"; set \"parent\"");
            }
            break;
        }
        case Kind::VnumRange:
            column.range = detail::ExpectString(detail::Require(json, "range", path), detail::JoinPath(path, "range"));
            break;
        default:
            break;
        }

        const auto* const sql = json.Find("sql");
        if (sql && sql->IsNull())
            column.sql.clear();
        else if (sql)
        {
            column.sql = detail::ExpectString(*sql, detail::JoinPath(path, "sql"));
            if (!detail::IsSqlName(column.sql))
                detail::SchemaFail(detail::JoinPath(path, "sql"), "\"" + column.sql + "\" is not a valid SQL column name");
        }
        else
        {
            column.sql = column.field;
            if (!detail::IsSqlName(column.sql))
                detail::SchemaFail(path, "field \"" + column.field + "\" is not a valid SQL column name; set \"sql\" (or null)");
        }
        column.sqlRange = detail::OptionalString(json, "sql_range", path, "");
        if (!column.sqlRange.empty() && !detail::IsSqlName(column.sqlRange))
            detail::SchemaFail(detail::JoinPath(path, "sql_range"), "\"" + column.sqlRange + "\" is not a valid SQL column name");
        column.sqlSet = detail::OptionalBool(json, "sql_set", path, false);
        if (column.sqlSet && column.kind != Kind::Enum && column.kind != Kind::Flags)
            detail::SchemaFail(detail::JoinPath(path, "sql_set"), "only enum and flags columns can be SQL SET/ENUM");
        if (column.sqlSet && column.kind == Kind::Enum && column.style.base != 1)
            detail::SchemaFail(detail::JoinPath(path, "sql_set"), "an SQL ENUM column needs \"base\": 1 (SQL ENUM indexes start at 1)");
        return column;
    }

    // Bind() skips a column whose field no layout has, so a typo would silently drop the value from the binary and the server.
    static void CheckColumnsBound(const Proto& proto, const Json& columns, const std::string& columnsPath)
    {
        std::vector<const Layout*> layouts;
        if (proto.binary)
        {
            layouts.push_back(proto.binary->layout);
            layouts.insert(layouts.end(), proto.binary->readAlso.begin(), proto.binary->readAlso.end());
        }
        if (proto.server)
            layouts.push_back(proto.server);

        for (std::size_t i = 0; i < proto.columns.size(); ++i)
        {
            const auto& json = columns.Items()[i];
            const auto path = detail::IndexPath(columnsPath, i);
            if (detail::OptionalBool(json, "unbound", path, false) || layouts.empty())
                continue;
            const auto check = [&](const std::string& field, std::string_view key) {
                const auto found = std::any_of(layouts.begin(), layouts.end(), [&](const Layout* layout) { return layout->Find(field) != nullptr; });
                if (!found)
                    detail::SchemaFail(detail::JoinPath(path, key), "no struct of this proto has \"" + field + "\" (set \"unbound\": true for a column that is only in txt/SQL)");
            };
            const auto& column = proto.columns[i];
            check(column.field, "field");
            if (column.kind == Kind::VnumRange)
                check(column.range, "range");
        }
    }

    static void ValidateBinding(const Proto& proto, const Layout& layout, const std::string& path)
    {
        for (const auto& column : proto.columns)
        {
            const auto check = [&](const std::string& field) {
                const auto* const leaf = layout.Find(field);
                if (!leaf)
                    return;
                const auto wantsText = column.kind == Kind::Text || column.kind == Kind::LocaleName;
                const auto wantsReal = column.kind == Kind::Real;
                const auto isText = leaf->scalar == Scalar::Char;
                const auto isReal = leaf->scalar == Scalar::F32 || leaf->scalar == Scalar::F64;
                if (wantsText != isText || wantsReal != isReal)
                    detail::SchemaFail(path, "column \"" + column.field + "\" (" + detail::KindName(column.kind) + ") cannot use " + layout.name + "." + field);
            };
            check(column.field);
            if (column.kind == Kind::VnumRange)
                check(column.range);
        }
    }

    BinarySpec LoadBinary(const Proto& proto, const Json& json, const std::string& path)
    {
        detail::ExpectObject(json, path);
        detail::CheckKeys(json, path, { "file", "container", "struct", "key", "sort", "read_also", "compress", "check_unread", "full_text" });
        BinarySpec spec;
        spec.file = detail::OptionalString(json, "file", path, proto.name + "_proto");

        const auto containerPath = detail::JoinPath(path, "container");
        const auto& container = detail::ExpectString(detail::Require(json, "container", path), containerPath);
        if (container == "MIPX")
            spec.container = Container::Item;
        else if (container == "MMPT")
            spec.container = Container::Mob;
        else
            detail::SchemaFail(containerPath, "expected \"MIPX\" or \"MMPT\"");

        const auto structPath = detail::JoinPath(path, "struct");
        spec.layout = &Resolve(detail::ExpectString(detail::Require(json, "struct", path), structPath), structPath);
        ValidateBinding(proto, *spec.layout, structPath);

        const auto keyPath = detail::JoinPath(path, "key");
        const auto& key = detail::Require(json, "key", path);
        if (!key.IsArray() || key.Items().size() != 4)
            detail::SchemaFail(keyPath, "expected 4 integers (the TEA key)");
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto value = detail::ExpectInteger(key.Items()[i], detail::IndexPath(keyPath, i));
            if (value < 0 || value > 0xFFFFFFFFLL)
                detail::SchemaFail(detail::IndexPath(keyPath, i), "outside the u32 range");
            spec.key[i] = static_cast<std::uint32_t>(value);
        }
        spec.sort = detail::OptionalBool(json, "sort", path, false);
        spec.checkUnread = detail::OptionalBool(json, "check_unread", path, false);
        spec.fullText = detail::OptionalBool(json, "full_text", path, false);
        const auto compress = detail::OptionalString(json, "compress", path, "lzo");
        if (compress == "snappy")
            spec.compress = Compression::Snappy;
        else if (compress != "lzo")
            detail::SchemaFail(detail::JoinPath(path, "compress"), "expected \"lzo\" or \"snappy\"");

        if (const auto* const also = json.Find("read_also"))
        {
            const auto alsoPath = detail::JoinPath(path, "read_also");
            const auto names = detail::StringList(*also, alsoPath);
            for (std::size_t i = 0; i < names.size(); ++i)
            {
                const auto itemPath = detail::IndexPath(alsoPath, i);
                const auto& layout = Resolve(names[i], itemPath);
                ValidateBinding(proto, layout, itemPath);
                auto sameSize = layout.size == spec.layout->size;
                for (const auto* const other : spec.readAlso)
                    sameSize = sameSize || other->size == layout.size;
                if (sameSize)
                    detail::SchemaFail(itemPath, "two binary layouts of " + std::to_string(layout.size) + " bytes cannot be told apart");
                spec.readAlso.push_back(&layout);
            }
        }
        return spec;
    }

    Proto LoadProto(const std::string& name, const Json& json, const std::string& path)
    {
        detail::ExpectObject(json, path);
        detail::CheckKeys(json, path, { "txt", "names", "country_names", "sql", "key", "binary", "server", "style", "columns", "rules" });
        Proto proto;
        proto.name = name;
        proto.txtFile = detail::OptionalString(json, "txt", path, name + "_proto.txt");
        proto.namesFile = detail::OptionalString(json, "names", path, name + "_names.txt");
        proto.countryNamesFile = detail::OptionalString(json, "country_names", path, std::string());
        proto.sqlTable = detail::OptionalString(json, "sql", path, name + "_proto");
        const auto style = LoadStyle(json.Find("style"), detail::JoinPath(path, "style"));

        const auto columnsPath = detail::JoinPath(path, "columns");
        const auto* const columns = json.Find("columns");
        if (!columns || !columns->IsArray() || columns->Items().empty())
            detail::SchemaFail(columnsPath, "expected a non-empty list of columns");
        for (std::size_t i = 0; i < columns->Items().size(); ++i)
            proto.columns.push_back(LoadColumn(proto, columns->Items()[i], style, detail::IndexPath(columnsPath, i)));

        const auto keyField = detail::OptionalString(json, "key", path, "vnum");
        proto.key = proto.Find(keyField);
        if (proto.key == kNoColumn || (proto.columns[proto.key].kind != Kind::Number && proto.columns[proto.key].kind != Kind::VnumRange))
            detail::SchemaFail(detail::JoinPath(path, "key"), "\"" + keyField + "\" must name a number or vnum_range column");

        for (std::size_t i = 0; i < proto.columns.size(); ++i)
        {
            if (proto.columns[i].kind == Kind::LocaleName)
            {
                if (proto.locale != kNoColumn)
                    detail::SchemaFail(detail::IndexPath(columnsPath, i), "only one locale_name column per proto");
                proto.locale = i;
            }
            if (proto.columns[i].kind == Kind::Text && proto.localeFallback == kNoColumn)
                proto.localeFallback = i;
        }

        if (const auto* const binary = json.Find("binary"))
            proto.binary = LoadBinary(proto, *binary, detail::JoinPath(path, "binary"));
        if (const auto* const server = json.Find("server"))
        {
            const auto serverPath = detail::JoinPath(path, "server");
            proto.server = &Resolve(detail::ExpectString(*server, serverPath), serverPath);
            ValidateBinding(proto, *proto.server, serverPath);
        }
        CheckColumnsBound(proto, *columns, columnsPath);
        if (const auto* const rules = json.Find("rules"))
        {
            const auto rulesPath = detail::JoinPath(path, "rules");
            if (!rules->IsArray())
                detail::SchemaFail(rulesPath, "expected a list of rules");
            for (std::size_t i = 0; i < rules->Items().size(); ++i)
                proto.rules.push_back(rules::CompileRule(proto, rules->Items()[i], detail::IndexPath(rulesPath, i)));
        }
        return proto;
    }

    void LoadProtos(const Json& protos)
    {
        detail::ExpectObject(protos, "protos");
        for (const auto& [name, value] : protos.Members())
            if (!detail::IgnoredKey(name))
                schema_.protos_.push_back(LoadProto(name, value, detail::JoinPath("protos", name)));
        if (schema_.protos_.empty())
            detail::SchemaFail("protos", "define at least one proto");
    }

    Schema& schema_;
    const Json* structs_ = nullptr;
    std::vector<std::string> resolving_;
};

inline Schema Schema::Load(const Json& json)
{
    Schema schema;
    try
    {
        Loader(schema).Load(json);
    }
    catch (const JsonError& error)
    {
        throw SchemaError(error.what());
    }
    return schema;
}

inline Schema Schema::ParseNamed(std::string_view text, const std::string& label)
{
    try
    {
        return Load(Json::Parse(text));
    }
    catch (const JsonError& error)
    {
        throw SchemaError(label + ": " + error.what());
    }
    catch (const SchemaError& error)
    {
        throw SchemaError(label + ": " + error.what());
    }
}

inline Schema Schema::Parse(std::string_view text)
{
    return ParseNamed(text, "schema");
}

inline Schema Schema::LoadFile(const std::filesystem::path& path)
{
    const auto content = ReadFile(path);
    if (!content)
        throw SchemaReadError("cannot read " + eterproto::PathToUtf8(path));
    return ParseNamed(*content, eterproto::PathToUtf8(path.filename()));
}

inline Schema Schema::FromParts(std::span<const std::string_view> parts)
{
    std::string text;
    for (const auto part : parts)
        text += part;
    return ParseNamed(text, "embedded schema");
}

}
