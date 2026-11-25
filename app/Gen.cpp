#include "Gen.h"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <vector>

namespace eterproto::app {
namespace {

const char* ScalarName(Scalar scalar)
{
    switch (scalar)
    {
    case Scalar::U8: return "u8";
    case Scalar::U16: return "u16";
    case Scalar::U32: return "u32";
    case Scalar::U64: return "u64";
    case Scalar::I8: return "i8";
    case Scalar::I16: return "i16";
    case Scalar::I32: return "i32";
    case Scalar::I64: return "i64";
    case Scalar::F32: return "f32";
    case Scalar::F64: return "f64";
    case Scalar::Char: return "char array";
    }
    return "type";
}

const char* KindName(Kind kind)
{
    switch (kind)
    {
    case Kind::Number: return "Number";
    case Kind::Real: return "Real";
    case Kind::Text: return "Text";
    case Kind::Enum: return "Enum";
    case Kind::Flags: return "Flags";
    case Kind::SubType: return "SubType";
    case Kind::VnumRange: return "VnumRange";
    case Kind::LocaleName: return "LocaleName";
    }
    return "Number";
}

std::string Quote(std::string_view text)
{
    std::string quoted = "\"";
    for (const auto c : text)
    {
        if (c == '"' || c == '\\')
            quoted += '\\';
        quoted += c;
    }
    return quoted + '"';
}

std::string NameList(const std::vector<std::string>& names)
{
    if (names.empty())
        return "std::vector<std::string>{}";
    std::string list = "{ ";
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        if (i)
            list += ", ";
        list += Quote(names[i]);
    }
    return list + " }";
}

template <class T>
std::string NumberList(const std::vector<T>& numbers)
{
    if (numbers.empty())
        return "{}";
    std::string list = "{ ";
    for (std::size_t i = 0; i < numbers.size(); ++i)
    {
        if (i)
            list += ", ";
        list += std::to_string(numbers[i]);
    }
    return list + " }";
}

class ProtoWriter
{
public:
    std::string TokenName(const TokenTable* table)
    {
        if (const auto it = tokens_.find(table); it != tokens_.end())
            return it->second;
        auto name = "t" + std::to_string(tokens_.size());
        tables_ += "    static const eterproto::TokenTable " + name + "(" + NameList(table->Names()) + (table->IsFlags() ? ", true" : "") + ");\n";
        tokens_.emplace(table, name);
        return name;
    }

    std::string SubTypeName(const SubTypeTable* table)
    {
        if (const auto it = subtypes_.find(table); it != subtypes_.end())
            return it->second;
        const auto parent = TokenName(table->Parent());
        auto name = "s" + std::to_string(subtypes_.size());
        std::string groups;
        for (const auto& [value, group] : table->Groups())
        {
            if (!groups.empty())
                groups += ",\n";
            groups += "        { " + std::to_string(value) + ", eterproto::TokenTable(" + NameList(group.Names()) + ") }";
        }
        tables_ += "    static const eterproto::SubTypeTable " + name + "(&" + parent + ", {\n" + groups + "\n    });\n";
        subtypes_.emplace(table, name);
        return name;
    }

    std::string Write(const Proto& proto)
    {
        std::string columns;
        for (std::size_t i = 0; i < proto.columns.size(); ++i)
        {
            const auto& c = proto.columns[i];
            columns += "        {\n            auto& c = p.columns[" + std::to_string(i) + "];\n";
            if (!c.label.empty())
                columns += "            c.label = " + Quote(c.label) + ";\n";
            columns += "            c.field = " + Quote(c.field) + ";\n";
            if (!c.range.empty())
                columns += "            c.range = " + Quote(c.range) + ";\n";
            if (c.kind != Kind::Number)
                columns += std::string("            c.kind = eterproto::Kind::") + KindName(c.kind) + ";\n";
            if (c.tokens)
                columns += "            c.tokens = &" + TokenName(c.tokens) + ";\n";
            if (c.subtypes)
                columns += "            c.subtypes = &" + SubTypeName(c.subtypes) + ";\n";
            if (c.parent != kNoColumn)
                columns += "            c.parent = " + std::to_string(c.parent) + ";\n";
            columns += "            c.style = { " + Quote(c.style.none) + ", " + Quote(c.style.join) + ", " + std::to_string(c.style.base) + " };\n";
            if (c.required)
                columns += "            c.required = true;\n";
            columns += "        }\n";
        }

        std::string rules;
        for (const auto& rule : proto.rules)
        {
            const auto def = std::find_if(rules::kRules.begin(), rules::kRules.end(), [&](const rules::RuleDef& d) { return d.name == rule.name; });
            if (def == rules::kRules.end())
                throw std::runtime_error("rule \"" + rule.name + "\" has no C++ body");
            rules += "        { " + Quote(rule.name) + ", " + std::to_string(rule.when) + ", " + NumberList(rule.columns) + ", " + NumberList(rule.numbers)
                + ", &" + std::string(def->cppName) + " },\n";
        }

        std::string body = "inline const eterproto::Proto& GetProto()\n{\n" + tables_;
        body += "    static const auto proto = [] {\n        eterproto::Proto p;\n";
        body += "        p.name = " + Quote(proto.name) + ";\n";
        body += "        p.columns.resize(" + std::to_string(proto.columns.size()) + ");\n";
        body += columns;
        if (!rules.empty())
            body += "        p.rules = {\n" + rules + "        };\n";
        body += "        p.key = " + std::to_string(proto.key) + ";\n";
        if (proto.locale != kNoColumn)
            body += "        p.locale = " + std::to_string(proto.locale) + ";\n";
        if (proto.localeFallback != kNoColumn)
            body += "        p.localeFallback = " + std::to_string(proto.localeFallback) + ";\n";
        body += "        return p;\n    }();\n    return proto;\n}\n";
        return body;
    }

private:
    std::string tables_;
    std::map<const TokenTable*, std::string> tokens_;
    std::map<const SubTypeTable*, std::string> subtypes_;
};

}

std::string GenerateHeader(const Schema& schema, const GenOptions& options)
{
    const auto& proto = schema.GetProto(options.proto);
    const auto* const layout = schema.FindLayout(options.structName);
    if (!layout)
        throw std::runtime_error("no struct \"" + options.structName + "\" in the schema");
    const auto ns = options.ns.empty() ? "eterproto_gen::" + proto.name : options.ns;

    std::string store;
    std::string asserts;
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
    {
        const auto& column = proto.columns[i];
        const auto label = Quote(column.Name());
        const auto index = std::to_string(i);
        const auto emit = [&](const std::string& field, const char* member) {
            const auto* const leaf = layout->Find(field);
            if (!leaf || leaf->cpp.empty())
                return;
            if (leaf->scalar == Scalar::Char)
                store += "    eterproto::StoreText(t." + leaf->cpp + ", row[" + index + "].text);\n";
            else if (leaf->scalar == Scalar::F32 || leaf->scalar == Scalar::F64)
                store += "    eterproto::StoreReal(t." + leaf->cpp + ", row[" + index + "].real);\n";
            else
                store += "    eterproto::Store(t." + leaf->cpp + ", row[" + index + "]." + member + ", ctx, " + label + ");\n";
            asserts += "static_assert(sizeof(std::declval<" + options.bind + "&>()." + leaf->cpp + ") >= " + std::to_string(leaf->size)
                + ", \"" + options.bind + "::" + leaf->cpp + " is narrower than the schema's " + ScalarName(leaf->scalar) + "\");\n";
        };
        emit(column.field, "number");
        if (column.kind == Kind::VnumRange)
            emit(column.range, "extra");
    }
    if (store.empty())
        throw std::runtime_error("struct \"" + options.structName + "\" has no field with a C++ path that matches a column of \"" + proto.name + "\"");

    ProtoWriter writer;
    const auto getProto = writer.Write(proto);

    std::string header = "// Generated by eterproto-cli gen";
    if (!options.schemaFile.empty())
        header += " from " + options.schemaFile;
    header += ": proto \"" + proto.name + "\", struct \"" + options.structName + "\" bound to " + options.bind + ".\n";
    header += "// Edit the schema and run eterproto-cli gen again instead of editing this file.\n";
    header += "#pragma once\n\n#include \"" + options.include + "\"\n\n#include <string>\n#include <utility>\n#include <vector>\n\n";
    header += "namespace " + ns + " {\n\n";
    header += getProto + "\n";
    header += "inline void Store(" + options.bind + "& t, const eterproto::Row& row, eterproto::Context& ctx)\n{\n" + store + "}\n\n";
    header += asserts;
    header += "\n}\n";
    return header;
}

}
