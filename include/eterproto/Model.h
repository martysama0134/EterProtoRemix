#pragma once

#include "Compression.h"
#include "Context.h"
#include "Row.h"
#include "Tokens.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace eterproto {

inline constexpr std::size_t kNoColumn = std::numeric_limits<std::size_t>::max();

enum class Scalar
{
    U8,
    U16,
    U32,
    U64,
    I8,
    I16,
    I32,
    I64,
    F32,
    F64,
    Char,
};

struct Leaf
{
    std::string path;
    std::string cpp;
    Scalar scalar = Scalar::U8;
    std::size_t offset = 0;
    std::size_t size = 0;
};

struct Layout
{
    std::string name;
    std::string label;           // "2026", "standard, 2012"; empty when the schema gives none
    std::size_t size = 0;
    std::vector<Leaf> leaves;

    // How messages name it: "r207 (2026)", or the bare name.
    std::string Display() const { return label.empty() ? name : name + " (" + label + ")"; }

    const Leaf* Find(std::string_view path) const
    {
        for (const auto& leaf : leaves)
            if (leaf.path == path)
                return &leaf;
        return nullptr;
    }
};

enum class Kind
{
    Number,
    Real,
    Text,
    Enum,
    Flags,
    SubType,
    VnumRange,
    LocaleName,
};

struct Column
{
    std::string label;
    std::string field;
    std::string range;
    Kind kind = Kind::Number;
    const TokenTable* tokens = nullptr;
    const SubTypeTable* subtypes = nullptr;
    std::size_t parent = kNoColumn;
    TokenStyle style;
    bool required = false;
    std::string sql;
    std::string sqlRange;
    bool sqlSet = false;
    std::string group;

    bool InText() const noexcept { return !label.empty(); }
    bool InSql() const noexcept { return !sql.empty(); }
    const std::string& Name() const noexcept { return label.empty() ? field : label; }
};

enum class Container
{
    Item,
    Mob,
};

struct BinarySpec
{
    std::string file;
    Container container = Container::Item;
    const Layout* layout = nullptr;
    std::vector<const Layout*> readAlso;
    std::array<std::uint32_t, 4> key{};
    bool sort = false;
    Compression compress = Compression::Lzo;
    // Warn when a read record has non-zero bytes in a field no column holds (they would be lost).
    bool checkUnread = false;
    // Text may use every byte of its field, with no terminating zero (the r199 and r207 clients store names that way).
    bool fullText = false;

    // The default layout first, then readAlso.
    std::vector<const Layout*> Readable() const
    {
        std::vector<const Layout*> layouts{ layout };
        layouts.insert(layouts.end(), readAlso.begin(), readAlso.end());
        return layouts;
    }

    const Layout* FindReadable(std::string_view name) const
    {
        for (const auto* const candidate : Readable())
            if (candidate->name == name)
                return candidate;
        return nullptr;
    }
};

struct Proto;

struct RuleCall
{
    std::string name;
    std::uint8_t when = kAllSources;
    std::vector<std::size_t> columns;
    std::vector<std::int64_t> numbers;
    void (*run)(const Proto&, const RuleCall&, Row&, const LoadInfo&, Context&) = nullptr;

    bool Applies(Source source) const noexcept { return (when & static_cast<std::uint8_t>(source)) != 0; }
};

struct Proto
{
    std::string name;
    std::string txtFile;
    std::string namesFile;
    // The names file inside a country folder (de/item_names.txt); empty: namesFile. Servers that keep only the
    // translated lines there often name it otherwise (item_names_orig.txt).
    std::string countryNamesFile;
    std::string sqlTable;
    std::optional<BinarySpec> binary;
    const Layout* server = nullptr;
    std::vector<Column> columns;
    std::vector<RuleCall> rules;
    std::size_t key = kNoColumn;
    std::size_t locale = kNoColumn;
    std::size_t localeFallback = kNoColumn;

    const std::string& CountryNames() const noexcept { return countryNamesFile.empty() ? namesFile : countryNamesFile; }

    std::size_t Find(std::string_view field) const
    {
        for (std::size_t i = 0; i < columns.size(); ++i)
            if (columns[i].field == field)
                return i;
        return kNoColumn;
    }

    Row MakeRow() const { return Row(columns.size()); }
};

inline void RunRules(const Proto& proto, Row& row, const LoadInfo& info, Context& ctx)
{
    for (const auto& rule : proto.rules)
        if (rule.Applies(info.source))
            rule.run(proto, rule, row, info, ctx);
}

// Row indexes in ascending key (vnum) order, stable for equal keys: txt and SQL are always written in this order
// (some servers stop reading at a vnum lower than the one before it).
inline std::vector<std::size_t> KeyOrder(const Proto& proto, std::span<const Row> rows)
{
    std::vector<std::size_t> order(rows.size());
    for (std::size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    if (proto.key != kNoColumn)
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            return rows[a][proto.key].number < rows[b][proto.key].number;
        });
    return order;
}

}
