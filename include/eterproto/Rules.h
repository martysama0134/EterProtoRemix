#pragma once

#include "Json.h"
#include "Model.h"
#include "RuleRun.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eterproto {

class SchemaError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

// The schema file could not be read: an IO problem, not a schema mistake.
class SchemaReadError : public SchemaError
{
public:
    using SchemaError::SchemaError;
};

namespace detail {

[[noreturn]] inline void SchemaFail(const std::string& path, const std::string& message)
{
    throw SchemaError(path + ": " + message);
}

inline bool IgnoredKey(std::string_view key)
{
    return !key.empty() && (key.front() == '$' || key.front() == '_');
}

inline std::string JoinPath(const std::string& path, std::string_view key)
{
    return path.empty() ? std::string(key) : path + "." + std::string(key);
}

inline std::string IndexPath(const std::string& path, std::size_t index)
{
    return path + "[" + std::to_string(index) + "]";
}

}

namespace rules {

class RuleArgs
{
public:
    RuleArgs(const Proto& proto, const Json& json, std::string path)
        : proto_(proto)
        , json_(json)
        , path_(std::move(path))
    {
    }

    const Proto& Owner() const noexcept { return proto_; }
    const std::string& Path() const noexcept { return path_; }

    const Json* Optional(std::string_view key)
    {
        used_.emplace_back(key);
        return json_.Find(key);
    }

    const Json& Required(std::string_view key)
    {
        const auto* const value = Optional(key);
        if (!value)
            detail::SchemaFail(path_, "missing \"" + std::string(key) + "\"");
        return *value;
    }

    std::size_t Column(std::string_view key)
    {
        return ResolveColumn(Required(key), detail::JoinPath(path_, key));
    }

    std::vector<std::size_t> Columns(std::string_view key)
    {
        const auto& value = Required(key);
        const auto path = detail::JoinPath(path_, key);
        if (!value.IsArray() || value.Items().empty())
            detail::SchemaFail(path, "expected a non-empty list of column fields");
        std::vector<std::size_t> columns;
        for (std::size_t i = 0; i < value.Items().size(); ++i)
            columns.push_back(ResolveColumn(value.Items()[i], detail::IndexPath(path, i)));
        return columns;
    }

    std::int64_t Integer(std::string_view key)
    {
        const auto& value = Required(key);
        if (!value.IsInteger())
            detail::SchemaFail(detail::JoinPath(path_, key), "expected an integer");
        return value.Integer();
    }

    std::vector<std::int64_t> Integers(std::string_view key)
    {
        const auto& value = Required(key);
        const auto path = detail::JoinPath(path_, key);
        if (!value.IsArray() || value.Items().empty())
            detail::SchemaFail(path, "expected a non-empty list of integers");
        std::vector<std::int64_t> numbers;
        for (std::size_t i = 0; i < value.Items().size(); ++i)
        {
            if (!value.Items()[i].IsInteger())
                detail::SchemaFail(detail::IndexPath(path, i), "expected an integer");
            numbers.push_back(value.Items()[i].Integer());
        }
        return numbers;
    }

    std::int64_t Token(std::string_view key, std::size_t column)
    {
        const auto& value = Required(key);
        const auto path = detail::JoinPath(path_, key);
        if (value.IsInteger())
            return value.Integer();
        const auto& target = proto_.columns[column];
        if (!value.IsString() || target.kind != Kind::Enum)
            detail::SchemaFail(path, "expected a number, or a token of column \"" + target.field + "\"");
        const auto index = target.tokens->Find(value.String());
        if (!index)
            detail::SchemaFail(path, "unknown token \"" + value.String() + "\"");
        return static_cast<std::int64_t>(*index) + target.style.base;
    }

    void Finish() const
    {
        for (const auto& member : json_.Members())
            if (!detail::IgnoredKey(member.first) && std::find(used_.begin(), used_.end(), member.first) == used_.end())
                detail::SchemaFail(detail::JoinPath(path_, member.first), "unknown argument");
    }

private:
    std::size_t ResolveColumn(const Json& value, const std::string& path) const
    {
        if (!value.IsString())
            detail::SchemaFail(path, "expected a column field name");
        const auto index = proto_.Find(value.String());
        if (index == kNoColumn)
            detail::SchemaFail(path, "unknown column \"" + value.String() + "\"");
        return index;
    }

    const Proto& proto_;
    const Json& json_;
    std::string path_;
    std::vector<std::string> used_;
};

inline RuleCall CompileClamp(RuleArgs& args)
{
    RuleCall call;
    call.columns = { args.Column("column") };
    call.numbers = { args.Integer("min"), args.Integer("max") };
    if (call.numbers[0] > call.numbers[1])
        detail::SchemaFail(args.Path(), "min is greater than max");
    call.run = &Clamp;
    return call;
}

inline RuleCall CompileSet(RuleArgs& args)
{
    RuleCall call;
    call.columns = { args.Column("column") };
    call.numbers = { args.Integer("value") };
    call.run = &Set;
    return call;
}

inline RuleCall CompileIndexOf(RuleArgs& args)
{
    RuleCall call;
    const auto target = args.Column("target");
    const auto columns = args.Columns("columns");
    call.columns = { target };
    call.columns.insert(call.columns.end(), columns.begin(), columns.end());
    call.numbers = { args.Token("token", columns.front()), args.Integer("default") };
    call.run = &IndexOf;
    return call;
}

inline RuleCall CompileClearIfEqual(RuleArgs& args)
{
    RuleCall call;
    const auto a = args.Column("a");
    const auto b = args.Column("b");
    const auto clear = args.Columns("clear");
    call.columns = { a, b };
    call.columns.insert(call.columns.end(), clear.begin(), clear.end());
    call.numbers = { args.Token("except", a) };
    call.run = &ClearIfEqual;
    return call;
}

inline RuleCall CompileVnumList(RuleArgs& args)
{
    RuleCall call;
    call.columns = { args.Column("column") };
    call.numbers = { args.Integer("span"), args.Integer("value"), args.Integer("otherwise") };
    const auto vnums = args.Integers("vnums");
    call.numbers.insert(call.numbers.end(), vnums.begin(), vnums.end());
    call.run = &VnumList;
    return call;
}

inline RuleCall CompileDefaultVnumRange(RuleArgs& args)
{
    if (args.Owner().columns[args.Owner().key].kind != Kind::VnumRange)
        detail::SchemaFail(args.Path(), "needs a vnum_range key column");
    RuleCall call;
    const auto column = args.Column("column");
    call.columns = { column };
    call.numbers = { args.Token("equals", column), args.Integer("range") };
    call.run = &DefaultVnumRange;
    return call;
}

inline RuleCall CompileSellPriceCheck(RuleArgs& args)
{
    RuleCall call;
    call.columns = { args.Column("gold"), args.Column("price") };
    call.numbers = { args.Integer("divide") };
    if (call.numbers[0] <= 0)
        detail::SchemaFail(detail::JoinPath(args.Path(), "divide"), "must be positive");
    call.run = &SellPriceCheck;
    return call;
}

struct RuleDef
{
    std::string_view name;
    RuleCall (*compile)(RuleArgs&);
    std::string_view cppName;
};

inline constexpr std::array<RuleDef, 7> kRules{ {
    { "clamp", &CompileClamp, "eterproto::rules::Clamp" },
    { "set", &CompileSet, "eterproto::rules::Set" },
    { "index_of", &CompileIndexOf, "eterproto::rules::IndexOf" },
    { "clear_if_equal", &CompileClearIfEqual, "eterproto::rules::ClearIfEqual" },
    { "vnum_list", &CompileVnumList, "eterproto::rules::VnumList" },
    { "default_vnum_range", &CompileDefaultVnumRange, "eterproto::rules::DefaultVnumRange" },
    { "sell_price_check", &CompileSellPriceCheck, "eterproto::rules::SellPriceCheck" },
} };

inline std::uint8_t ParseWhen(const Json& json, const std::string& path)
{
    if (!json.IsArray() || json.Items().empty())
        detail::SchemaFail(path, "expected a non-empty list of txt, sql, bin, server");
    std::uint8_t mask = 0;
    for (std::size_t i = 0; i < json.Items().size(); ++i)
    {
        const auto& item = json.Items()[i];
        const auto text = item.IsString() ? std::string_view(item.String()) : std::string_view{};
        if (text == "txt")
            mask |= static_cast<std::uint8_t>(Source::Text);
        else if (text == "sql")
            mask |= static_cast<std::uint8_t>(Source::Sql);
        else if (text == "bin")
            mask |= static_cast<std::uint8_t>(Source::Bin);
        else if (text == "server")
            mask |= static_cast<std::uint8_t>(Source::Server);
        else
            detail::SchemaFail(detail::IndexPath(path, i), "expected txt, sql, bin or server");
    }
    return mask;
}

inline RuleCall CompileRule(const Proto& proto, const Json& json, const std::string& path)
{
    if (!json.IsObject())
        detail::SchemaFail(path, "a rule is an object with a \"rule\" name");
    RuleArgs args(proto, json, path);
    const auto& name = args.Required("rule");
    if (!name.IsString())
        detail::SchemaFail(detail::JoinPath(path, "rule"), "expected a rule name");
    const auto def = std::find_if(kRules.begin(), kRules.end(), [&](const RuleDef& rule) { return rule.name == name.String(); });
    if (def == kRules.end())
    {
        std::string known;
        for (const auto& rule : kRules)
        {
            if (!known.empty())
                known += ", ";
            known += rule.name;
        }
        detail::SchemaFail(detail::JoinPath(path, "rule"), "unknown rule \"" + name.String() + "\" (known: " + known + ")");
    }
    auto call = def->compile(args);
    call.name = name.String();
    if (const auto* when = args.Optional("when"))
        call.when = ParseWhen(*when, detail::JoinPath(path, "when"));
    args.Finish();
    return call;
}

}

}
