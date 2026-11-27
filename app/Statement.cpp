#include "Statement.h"

#include <eterproto/Text.h>
#include <eterproto/TextRow.h>
#include <eterproto/Tokens.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <utility>

namespace eterproto::app {

StatementError::StatementError(std::size_t position, std::string message)
    : std::runtime_error(std::move(message))
    , position_(position)
{
}

namespace detail {

// Items have no LEVEL column: in conditions LEVEL is the value of the first limit pair whose type is LEVEL (0 when
// none is). This column index stands for it.
constexpr std::size_t kItemLevel = kNoColumn - 1;

struct LimitPair
{
    std::size_t type = kNoColumn;
    std::size_t value = kNoColumn;
    std::int64_t level = 0;   // the LEVEL token as stored
};

std::vector<LimitPair> LevelLimits(const Proto& proto)
{
    std::vector<LimitPair> pairs;
    if (proto.Find("level") != kNoColumn)
        return pairs;
    for (std::size_t i = 0;; ++i)
    {
        const auto index = std::to_string(i);
        LimitPair pair{ proto.Find("limits[" + index + "].type"), proto.Find("limits[" + index + "].value") };
        if (pair.type == kNoColumn || pair.value == kNoColumn)
            return pairs;
        const auto& type = proto.columns[pair.type];
        if (type.kind != Kind::Enum || !type.tokens)
            return pairs;
        const auto level = type.tokens->Find("LEVEL");
        if (!level)
            return pairs;
        pair.level = static_cast<std::int64_t>(*level) + type.style.base;
        pairs.push_back(pair);
    }
}

double ItemLevel(const EditTable& table, std::size_t row)
{
    const auto& values = table.At(row);
    for (const auto& pair : LevelLimits(table.Schema()))
        if (values[pair.type].number == pair.level)
            return static_cast<double>(values[pair.value].number);
    return 0;
}

// The schema column, or a plain number column named LEVEL for kItemLevel.
const Column& SchemaColumn(const Proto& proto, std::size_t column)
{
    static const Column level = [] {
        Column c;
        c.label = "LEVEL";
        c.field = "level";
        return c;
    }();
    return column == kItemLevel ? level : proto.columns[column];
}

struct FlagSet
{
    std::uint64_t bits = 0;
    Unknown unknown;
};

struct Expr
{
    enum class Op
    {
        Number,
        Text,
        Column,
        Unknown,
        SubToken,
        Add,
        Sub,
        Mul,
        Div,
        Neg,
        Min,
        Max,
        Round,
        Floor,
        Ceil,
    };

    Op op = Op::Number;
    double number = 0;
    std::string text;                   // Text: bytes in the column's code page; Unknown/SubToken: the token
    std::size_t column = kNoColumn;     // Column; SubToken: the subtype column
    std::size_t position = 0;
    std::vector<Expr> args;
};

struct Condition
{
    enum class Op
    {
        And,
        Or,
        Not,
        Compare,
        In,
        Between,
        Has,
        FlagsEqual,
        Like,
    };

    Op op = Op::Compare;
    std::size_t column = kNoColumn;
    std::string compare;
    std::vector<Expr> values;
    std::vector<Condition> children;
    FlagSet flags;
    std::u32string pattern;
    bool negate = false;
};

struct Assignment
{
    enum class Mode
    {
        Value,
        FlagsReplace,
        FlagsEdit,
    };

    Mode mode = Mode::Value;
    std::size_t column = kNoColumn;
    std::size_t position = 0;
    Expr value;
    FlagSet replace;
    std::vector<std::pair<char, FlagSet>> edits;
};

struct UpdatePlan
{
    std::vector<Assignment> assignments;
    std::optional<Condition> where;
};

namespace {

enum class Tk
{
    End,
    Ident,
    Quoted,
    String,
    Number,
    Symbol,
};

struct Lexeme
{
    Tk kind = Tk::End;
    std::string text;
    double number = 0;
    std::size_t position = 1;
};

char Lower(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool EqualsNoCase(std::string_view a, std::string_view b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (Lower(a[i]) != Lower(b[i]))
            return false;
    return true;
}

std::string LowerText(std::string_view text)
{
    std::string out(text);
    for (auto& c : out)
        c = Lower(c);
    return out;
}

bool IsAlpha(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

bool IsDigit(char c)
{
    return c >= '0' && c <= '9';
}

// 1-based character column of a byte offset in UTF-8 text.
std::size_t ColumnAt(std::string_view text, std::size_t offset)
{
    std::size_t column = 1;
    for (std::size_t i = 0; i < offset && i < text.size(); ++i)
        if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
            ++column;
    return column;
}

std::vector<Lexeme> Lex(std::string_view text)
{
    std::vector<Lexeme> out;
    std::size_t i = 0;
    while (true)
    {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r' || text[i] == '\n'))
            ++i;
        Lexeme lexeme;
        lexeme.position = ColumnAt(text, i);
        if (i >= text.size())
        {
            out.push_back(lexeme);
            return out;
        }
        const auto c = text[i];
        if (IsAlpha(c))
        {
            const auto start = i;
            while (i < text.size() && (IsAlpha(text[i]) || IsDigit(text[i])))
                ++i;
            lexeme.kind = Tk::Ident;
            lexeme.text = text.substr(start, i - start);
        }
        else if (c == '"' || c == '\'')
        {
            lexeme.kind = c == '"' ? Tk::Quoted : Tk::String;
            ++i;
            auto closed = false;
            while (i < text.size())
            {
                if (text[i] == c)
                {
                    if (i + 1 < text.size() && text[i + 1] == c)
                    {
                        lexeme.text += c;
                        i += 2;
                        continue;
                    }
                    ++i;
                    closed = true;
                    break;
                }
                lexeme.text += text[i++];
            }
            if (!closed)
                throw StatementError(lexeme.position, c == '"' ? "unterminated quoted name" : "unterminated string");
        }
        else if (IsDigit(c) || (c == '.' && i + 1 < text.size() && IsDigit(text[i + 1])))
        {
            const auto start = i;
            while (i < text.size() && IsDigit(text[i]))
                ++i;
            if (i < text.size() && text[i] == '.')
            {
                ++i;
                while (i < text.size() && IsDigit(text[i]))
                    ++i;
            }
            lexeme.kind = Tk::Number;
            lexeme.text = text.substr(start, i - start);
            lexeme.number = std::strtod(lexeme.text.c_str(), nullptr);
        }
        else
        {
            static constexpr std::string_view kTwo[] = { "!=", "<>", "<=", ">=" };
            lexeme.kind = Tk::Symbol;
            for (const auto two : kTwo)
                if (text.substr(i, 2) == two)
                    lexeme.text = two;
            if (lexeme.text.empty())
            {
                if (std::string_view("=<>+-*/(),|;").find(c) == std::string_view::npos)
                    throw StatementError(lexeme.position, std::string("unexpected character '") + c + "'");
                lexeme.text = std::string(1, c);
            }
            i += lexeme.text.size();
        }
        out.push_back(std::move(lexeme));
    }
}

std::size_t Distance(std::string_view a, std::string_view b)
{
    std::vector<std::size_t> previous(b.size() + 1);
    std::vector<std::size_t> current(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j)
        previous[j] = j;
    for (std::size_t i = 1; i <= a.size(); ++i)
    {
        current[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j)
        {
            const auto cost = Lower(a[i - 1]) == Lower(b[j - 1]) ? 0 : 1;
            current[j] = std::min({ previous[j] + 1, current[j - 1] + 1, previous[j - 1] + cost });
        }
        std::swap(previous, current);
    }
    return previous[b.size()];
}

std::string Suggestion(std::string_view word, const std::vector<std::string>& candidates)
{
    std::string best;
    auto bestDistance = std::size_t{ 3 };
    for (const auto& candidate : candidates)
    {
        const auto distance = Distance(word, candidate);
        if (distance < bestDistance && distance < std::max<std::size_t>(word.size(), 1))
        {
            best = candidate;
            bestDistance = distance;
        }
    }
    return best.empty() ? std::string() : " (did you mean " + best + "?)";
}

bool IsTextKind(Kind kind)
{
    return kind == Kind::Text || kind == Kind::LocaleName;
}

std::u32string DecodeUtf8(std::string_view text)
{
    std::u32string out;
    for (std::size_t i = 0; i < text.size();)
    {
        const auto c = static_cast<unsigned char>(text[i]);
        const auto length = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (length == 0 || i + length > text.size())
        {
            out += U'�';
            ++i;
            continue;
        }
        char32_t code = length == 1 ? c : length == 2 ? (c & 0x1F) : length == 3 ? (c & 0x0F) : (c & 0x07);
        for (int k = 1; k < length; ++k)
            code = (code << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
        out += code;
        i += static_cast<std::size_t>(length);
    }
    return out;
}

char32_t Fold(char32_t c)
{
    return c >= U'A' && c <= U'Z' ? c - U'A' + U'a' : c;
}

// SQL LIKE: % any run, _ one character; ASCII letters compare case-insensitively.
bool Like(const std::u32string& text, const std::u32string& pattern)
{
    std::size_t t = 0;
    std::size_t p = 0;
    auto starP = std::u32string::npos;
    std::size_t starT = 0;
    while (t < text.size())
    {
        if (p < pattern.size() && pattern[p] == U'%')
        {
            starP = p++;
            starT = t;
        }
        else if (p < pattern.size() && (pattern[p] == U'_' || Fold(pattern[p]) == Fold(text[t])))
        {
            ++p;
            ++t;
        }
        else if (starP != std::u32string::npos)
        {
            p = starP + 1;
            t = ++starT;
        }
        else
            return false;
    }
    while (p < pattern.size() && pattern[p] == U'%')
        ++p;
    return p == pattern.size();
}

struct TokenRef
{
    enum class Kind
    {
        Known,
        Unknown,
        Sub,
    };

    Kind kind = Kind::Known;
    std::int64_t value = 0;
    std::string name;
};

class Parser
{
public:
    Parser(std::string_view text, const EditTable& table, const Codepages& codepages)
        : lexemes_(Lex(text))
        , table_(table)
        , proto_(table.Schema())
        , codepages_(codepages)
    {
    }

    std::shared_ptr<UpdatePlan> ParseUpdate()
    {
        const auto& first = Next();
        if (!IsKeyword(first, "UPDATE"))
            Fail(first, "expected UPDATE");
        const auto& name = Next();
        if (name.kind != Tk::Ident)
            Fail(name, "expected a proto name");
        if (!EqualsNoCase(name.text, proto_.name) && !EqualsNoCase(name.text, proto_.name + "_proto"))
            Fail(name, "the statement is for \"" + name.text + "\" but this table is " + proto_.name);
        ExpectKeyword("SET");

        auto plan = std::make_shared<UpdatePlan>();
        do
        {
            auto assignment = ParseAssignment();
            for (const auto& other : plan->assignments)
                if (other.column == assignment.column)
                    throw StatementError(assignment.position, SchemaColumn(proto_, assignment.column).Name() + " is assigned twice");
            plan->assignments.push_back(std::move(assignment));
        } while (AcceptSymbol(","));
        if (AcceptKeyword("WHERE"))
            plan->where = ParseOr();
        Finish();
        return plan;
    }

    std::shared_ptr<Condition> ParseFilter()
    {
        if (Peek().kind == Tk::End)
            return nullptr;
        auto condition = std::make_shared<Condition>(ParseOr());
        Finish();
        return condition;
    }

private:
    const Lexeme& Peek(std::size_t ahead = 0) const { return lexemes_[std::min(index_ + ahead, lexemes_.size() - 1)]; }

    const Lexeme& Next()
    {
        const auto& lexeme = lexemes_[index_];
        if (index_ + 1 < lexemes_.size())
            ++index_;
        return lexeme;
    }

    static bool IsKeyword(const Lexeme& lexeme, std::string_view keyword) { return lexeme.kind == Tk::Ident && EqualsNoCase(lexeme.text, keyword); }
    static bool IsSymbol(const Lexeme& lexeme, std::string_view symbol) { return lexeme.kind == Tk::Symbol && lexeme.text == symbol; }

    bool AcceptKeyword(std::string_view keyword)
    {
        if (!IsKeyword(Peek(), keyword))
            return false;
        Next();
        return true;
    }

    void ExpectKeyword(std::string_view keyword)
    {
        if (!AcceptKeyword(keyword))
            Fail(Peek(), "expected " + std::string(keyword));
    }

    bool AcceptSymbol(std::string_view symbol)
    {
        if (!IsSymbol(Peek(), symbol))
            return false;
        Next();
        return true;
    }

    void ExpectSymbol(std::string_view symbol)
    {
        if (!AcceptSymbol(symbol))
            Fail(Peek(), "expected \"" + std::string(symbol) + "\"");
    }

    [[noreturn]] static void Fail(const Lexeme& at, std::string message) { throw StatementError(at.position, std::move(message)); }

    void Finish()
    {
        const auto& end = Peek();
        if (IsSymbol(end, ";"))
        {
            Next();
            if (Peek().kind != Tk::End)
                Fail(end, "only one statement per run");
            return;
        }
        if (end.kind != Tk::End)
            Fail(end, "unexpected \"" + (end.text.empty() ? std::string("end") : end.text) + "\"");
    }

    const std::string& Name(std::size_t column) const { return SchemaColumn(proto_, column).Name(); }

    std::optional<std::size_t> FindColumn(const Lexeme& lexeme) const
    {
        if (lexeme.kind != Tk::Ident && lexeme.kind != Tk::Quoted)
            return std::nullopt;
        for (std::size_t i = 0; i < proto_.columns.size(); ++i)
            if (!proto_.columns[i].label.empty() && EqualsNoCase(proto_.columns[i].label, lexeme.text))
                return i;
        for (std::size_t i = 0; i < proto_.columns.size(); ++i)
            if (EqualsNoCase(proto_.columns[i].field, lexeme.text))
                return i;
        if (EqualsNoCase(lexeme.text, "LEVEL") && !LevelLimits(proto_).empty())
            return kItemLevel;
        return std::nullopt;
    }

    std::size_t ParseColumn()
    {
        const auto& lexeme = Peek();
        if (lexeme.kind != Tk::Ident && lexeme.kind != Tk::Quoted)
            Fail(lexeme, "expected a column");
        const auto column = FindColumn(lexeme);
        if (!column)
        {
            std::vector<std::string> names;
            for (const auto& c : proto_.columns)
                names.push_back(c.Name());
            Fail(lexeme, "unknown column \"" + lexeme.text + "\" (proto " + proto_.name + ")" + Suggestion(lexeme.text, names));
        }
        Next();
        return *column;
    }

    const std::vector<std::string>& DataUnknown(std::size_t column) const
    {
        const auto it = dataUnknown_.find(column);
        if (it != dataUnknown_.end())
            return it->second;
        std::vector<std::string> names;
        for (std::size_t row = 0; row < table_.Size(); ++row)
            if (const auto* const unknown = table_.UnknownAt(row, column))
                for (const auto& name : *unknown)
                    if (std::find(names.begin(), names.end(), name) == names.end())
                        names.push_back(name);
        return dataUnknown_.emplace(column, std::move(names)).first->second;
    }

    static std::optional<std::size_t> FindName(const std::vector<std::string>& names, std::string_view name)
    {
        for (std::size_t i = 0; i < names.size(); ++i)
            if (names[i] == name)
                return i;
        for (std::size_t i = 0; i < names.size(); ++i)
            if (EqualsNoCase(names[i], name))
                return i;
        return std::nullopt;
    }

    std::optional<TokenRef> FindToken(std::size_t column, std::string_view name) const
    {
        const auto& c = SchemaColumn(proto_, column);
        switch (c.kind)
        {
        case Kind::Enum:
            if (const auto index = FindName(c.tokens->Names(), name))
                return TokenRef{ TokenRef::Kind::Known, static_cast<std::int64_t>(*index) + c.style.base, c.tokens->Name(*index) };
            if (!c.style.none.empty() && EqualsNoCase(c.style.none, name))
                return TokenRef{ TokenRef::Kind::Known, NoneValue(c.style), c.style.none };
            break;
        case Kind::Flags:
            if (const auto index = FindName(c.tokens->Names(), name); index && *index < 64)
                return TokenRef{ TokenRef::Kind::Known, static_cast<std::int64_t>(std::uint64_t{ 1 } << *index), c.tokens->Name(*index) };
            break;
        case Kind::SubType:
            for (const auto& [parent, group] : c.subtypes->Groups())
                if (const auto index = FindName(group.Names(), name))
                    return TokenRef{ TokenRef::Kind::Sub, 0, group.Name(*index) };
            break;
        default:
            return std::nullopt;
        }
        if (const auto index = FindName(DataUnknown(column), name))
            return TokenRef{ TokenRef::Kind::Unknown, 0, DataUnknown(column)[*index] };
        return std::nullopt;
    }

    [[noreturn]] void TokenError(std::size_t column, const Lexeme& lexeme) const
    {
        const auto& c = SchemaColumn(proto_, column);
        std::vector<std::string> names = DataUnknown(column);
        if (c.tokens)
            names.insert(names.end(), c.tokens->Names().begin(), c.tokens->Names().end());
        if (c.subtypes)
            for (const auto& [parent, group] : c.subtypes->Groups())
                names.insert(names.end(), group.Names().begin(), group.Names().end());
        Fail(lexeme, "unknown token \"" + lexeme.text + "\" for " + Name(column) + Suggestion(lexeme.text, names));
    }

    bool IsTokenColumn(std::size_t column) const
    {
        if (column == kNoColumn)
            return false;
        const auto kind = SchemaColumn(proto_, column).kind;
        return kind == Kind::Enum || kind == Kind::Flags || kind == Kind::SubType;
    }

    void RequireNumber(const Expr& expr, std::size_t context) const
    {
        if (expr.op == Expr::Op::Text)
            throw StatementError(expr.position, context == kNoColumn ? std::string("expected a number") : Name(context) + " needs a number");
        if (expr.op == Expr::Op::Column && IsTextKind(SchemaColumn(proto_, expr.column).kind))
            throw StatementError(expr.position, Name(expr.column) + " is text");
        if (expr.op == Expr::Op::Column && SchemaColumn(proto_, expr.column).kind == Kind::Flags && context != expr.column)
            throw StatementError(expr.position, Name(expr.column) + " is a flags column; use HAS");
        if (expr.op == Expr::Op::Unknown)
            throw StatementError(expr.position, "\"" + expr.text + "\" is not in the schema; it can only be compared with = or != or assigned");
    }

    Expr Binary(Expr::Op op, std::size_t position, Expr left, Expr right, std::size_t context) const
    {
        RequireNumber(left, context);
        RequireNumber(right, context);
        Expr expr;
        expr.op = op;
        expr.position = position;
        expr.args.push_back(std::move(left));
        expr.args.push_back(std::move(right));
        return expr;
    }

    Expr ParseExpr(std::size_t context)
    {
        auto left = ParseTerm(context);
        while (IsSymbol(Peek(), "+") || IsSymbol(Peek(), "-"))
        {
            const auto& op = Next();
            auto right = ParseTerm(context);
            left = Binary(op.text == "+" ? Expr::Op::Add : Expr::Op::Sub, op.position, std::move(left), std::move(right), context);
        }
        return left;
    }

    Expr ParseTerm(std::size_t context)
    {
        auto left = ParseUnary(context);
        while (IsSymbol(Peek(), "*") || IsSymbol(Peek(), "/"))
        {
            const auto& op = Next();
            auto right = ParseUnary(context);
            left = Binary(op.text == "*" ? Expr::Op::Mul : Expr::Op::Div, op.position, std::move(left), std::move(right), context);
        }
        return left;
    }

    Expr ParseUnary(std::size_t context)
    {
        if (IsSymbol(Peek(), "-"))
        {
            const auto& op = Next();
            auto operand = ParseUnary(context);
            RequireNumber(operand, context);
            Expr expr;
            expr.op = Expr::Op::Neg;
            expr.position = op.position;
            expr.args.push_back(std::move(operand));
            return expr;
        }
        if (AcceptSymbol("+"))
            return ParseUnary(context);
        return ParsePrimary(context);
    }

    Expr ParsePrimary(std::size_t context)
    {
        const auto& lexeme = Peek();
        Expr expr;
        expr.position = lexeme.position;
        if (lexeme.kind == Tk::Number)
        {
            Next();
            expr.number = lexeme.number;
            return expr;
        }
        if (AcceptSymbol("("))
        {
            expr = ParseExpr(context);
            ExpectSymbol(")");
            return expr;
        }
        if (lexeme.kind == Tk::String)
        {
            Next();
            expr.op = Expr::Op::Text;
            expr.text = lexeme.text;
            return expr;
        }
        if (lexeme.kind == Tk::Ident && IsSymbol(Peek(1), "("))
        {
            static const std::pair<std::string_view, Expr::Op> kFunctions[] = {
                { "MIN", Expr::Op::Min }, { "MAX", Expr::Op::Max }, { "ROUND", Expr::Op::Round }, { "FLOOR", Expr::Op::Floor }, { "CEIL", Expr::Op::Ceil },
            };
            for (const auto& [name, op] : kFunctions)
            {
                if (!EqualsNoCase(lexeme.text, name))
                    continue;
                Next();
                Next();
                expr.op = op;
                const auto arity = op == Expr::Op::Min || op == Expr::Op::Max ? 2u : 1u;
                for (unsigned i = 0; i < arity; ++i)
                {
                    if (i)
                        ExpectSymbol(",");
                    auto arg = ParseExpr(context);
                    RequireNumber(arg, context);
                    expr.args.push_back(std::move(arg));
                }
                ExpectSymbol(")");
                return expr;
            }
        }
        if (lexeme.kind == Tk::Ident || lexeme.kind == Tk::Quoted)
        {
            if (IsTokenColumn(context) && lexeme.kind == Tk::Ident)
            {
                const auto& c = SchemaColumn(proto_, context);
                if (const auto index = FindName(c.tokens ? c.tokens->Names() : std::vector<std::string>{}, lexeme.text); index || c.kind == Kind::SubType || (!c.style.none.empty() && EqualsNoCase(c.style.none, lexeme.text)))
                {
                    if (const auto token = FindToken(context, lexeme.text); token && token->kind != TokenRef::Kind::Unknown)
                        return TokenExpr(*token, context, lexeme);
                }
            }
            if (const auto column = FindColumn(lexeme))
            {
                Next();
                expr.op = Expr::Op::Column;
                expr.column = *column;
                return expr;
            }
            if (IsTokenColumn(context) && lexeme.kind == Tk::Ident)
            {
                if (const auto token = FindToken(context, lexeme.text))
                    return TokenExpr(*token, context, lexeme);
                TokenError(context, lexeme);
            }
            ParseColumn();
        }
        Fail(lexeme, "expected a value");
    }

    Expr TokenExpr(const TokenRef& token, std::size_t context, const Lexeme& lexeme)
    {
        Next();
        Expr expr;
        expr.position = lexeme.position;
        switch (token.kind)
        {
        case TokenRef::Kind::Known:
            expr.number = static_cast<double>(token.value);
            break;
        case TokenRef::Kind::Unknown:
            expr.op = Expr::Op::Unknown;
            expr.text = token.name;
            break;
        case TokenRef::Kind::Sub:
            expr.op = Expr::Op::SubToken;
            expr.text = token.name;
            expr.column = context;
            break;
        }
        return expr;
    }

    // A value for a non-text, non-flags column; an unknown token only where allowUnknown.
    Expr ParseValue(std::size_t column, bool allowUnknown)
    {
        auto expr = ParseExpr(column);
        if (expr.op == Expr::Op::Unknown && allowUnknown)
            return expr;
        RequireNumber(expr, column);
        return expr;
    }

    Expr ParseTextValue(std::size_t column)
    {
        const auto& lexeme = Peek();
        Expr expr;
        expr.position = lexeme.position;
        if (lexeme.kind == Tk::String)
        {
            Next();
            const auto codepage = codepages_.For(SchemaColumn(proto_, column).kind);
            const auto bytes = codepages_.Encode(lexeme.text, SchemaColumn(proto_, column).kind);
            if (!bytes)
                Fail(lexeme, "'" + lexeme.text + "' can't be written in code page " + std::to_string(codepage));
            expr.op = Expr::Op::Text;
            expr.text = *bytes;
            return expr;
        }
        if (const auto other = FindColumn(lexeme); other && IsTextKind(SchemaColumn(proto_, *other).kind))
        {
            Next();
            expr.op = Expr::Op::Column;
            expr.column = *other;
            return expr;
        }
        if (lexeme.kind == Tk::Ident || lexeme.kind == Tk::Quoted)
        {
            if (!FindColumn(lexeme))
                ParseColumn();
        }
        Fail(lexeme, Name(column) + " needs text");
    }

    void ParseFlagItem(std::size_t column, FlagSet& set)
    {
        const auto& lexeme = Peek();
        if (lexeme.kind == Tk::Number)
        {
            Next();
            set.bits |= static_cast<std::uint64_t>(lexeme.number);
            return;
        }
        if (lexeme.kind != Tk::Ident)
            Fail(lexeme, "expected a token of " + Name(column));
        const auto token = FindToken(column, lexeme.text);
        if (!token)
        {
            if (EqualsNoCase(lexeme.text, "NONE"))
            {
                Next();
                return;
            }
            TokenError(column, lexeme);
        }
        Next();
        if (token->kind == TokenRef::Kind::Known)
            set.bits |= static_cast<std::uint64_t>(token->value);
        else if (std::find(set.unknown.begin(), set.unknown.end(), token->name) == set.unknown.end())
            set.unknown.push_back(token->name);
    }

    FlagSet ParseFlagList(std::size_t column, bool allowComma)
    {
        FlagSet set;
        ParseFlagItem(column, set);
        while (true)
        {
            if (AcceptSymbol("|"))
                ParseFlagItem(column, set);
            else if (allowComma && IsSymbol(Peek(), ",") && Peek(1).kind == Tk::Ident && FindToken(column, Peek(1).text) && !IsSymbol(Peek(2), "="))
            {
                Next();
                ParseFlagItem(column, set);
            }
            else
                return set;
        }
    }

    Assignment ParseAssignment()
    {
        const auto& at = Peek();
        Assignment assignment;
        assignment.position = at.position;
        assignment.column = ParseColumn();
        if (assignment.column == kItemLevel)
        {
            const auto pair = LevelLimits(proto_).front();
            Fail(at, "an item's LEVEL comes from its limits: set " + Name(pair.value) + " where " + Name(pair.type) + " = LEVEL");
        }
        const auto& column = SchemaColumn(proto_, assignment.column);
        if (assignment.column == proto_.key)
            Fail(at, "the key column " + column.Name() + " can't be updated");
        if (!column.InText() && column.kind != Kind::LocaleName)
            Fail(at, column.Name() + " is not in the txt file");
        ExpectSymbol("=");
        if (IsTextKind(column.kind))
            assignment.value = ParseTextValue(assignment.column);
        else if (column.kind == Kind::Flags)
        {
            const auto self = FindColumn(Peek());
            const auto isToken = Peek().kind == Tk::Ident && FindToken(assignment.column, Peek().text);
            if (self == assignment.column)
            {
                Next();
                assignment.mode = Assignment::Mode::FlagsEdit;
                while (IsSymbol(Peek(), "+") || IsSymbol(Peek(), "-"))
                {
                    const auto op = Next().text[0];
                    FlagSet item;
                    ParseFlagItem(assignment.column, item);
                    assignment.edits.emplace_back(op, std::move(item));
                }
            }
            else if (self && !isToken)
                Fail(Peek(), "use " + column.Name() + " + TOKEN, " + column.Name() + " - TOKEN or a token list");
            else
            {
                assignment.mode = Assignment::Mode::FlagsReplace;
                assignment.replace = ParseFlagList(assignment.column, true);
            }
        }
        else
            assignment.value = ParseValue(assignment.column, column.kind == Kind::Enum || column.kind == Kind::SubType);
        return assignment;
    }

    Condition ParseOr()
    {
        auto left = ParseAnd();
        if (!IsKeyword(Peek(), "OR"))
            return left;
        Condition node;
        node.op = Condition::Op::Or;
        node.children.push_back(std::move(left));
        while (AcceptKeyword("OR"))
            node.children.push_back(ParseAnd());
        return node;
    }

    Condition ParseAnd()
    {
        auto left = ParseNot();
        if (!IsKeyword(Peek(), "AND"))
            return left;
        Condition node;
        node.op = Condition::Op::And;
        node.children.push_back(std::move(left));
        while (AcceptKeyword("AND"))
            node.children.push_back(ParseNot());
        return node;
    }

    Condition ParseNot()
    {
        if (AcceptKeyword("NOT"))
        {
            Condition node;
            node.op = Condition::Op::Not;
            node.children.push_back(ParseNot());
            return node;
        }
        return ParsePredicate();
    }

    Condition ParsePredicate()
    {
        if (AcceptSymbol("("))
        {
            auto inner = ParseOr();
            ExpectSymbol(")");
            return inner;
        }
        Condition node;
        node.column = ParseColumn();
        const auto& column = SchemaColumn(proto_, node.column);
        const auto kind = column.kind;
        const auto text = IsTextKind(kind);
        const auto allowUnknown = kind == Kind::Enum || kind == Kind::SubType;
        node.negate = AcceptKeyword("NOT");
        if (AcceptKeyword("IN"))
        {
            if (kind == Kind::Flags)
                Fail(Peek(), column.Name() + " is a flags column; use HAS");
            node.op = Condition::Op::In;
            ExpectSymbol("(");
            do
                node.values.push_back(text ? ParseTextValue(node.column) : ParseValue(node.column, allowUnknown));
            while (AcceptSymbol(","));
            ExpectSymbol(")");
            return node;
        }
        if (AcceptKeyword("BETWEEN"))
        {
            if (text || kind == Kind::Flags)
                Fail(Peek(), column.Name() + (text ? " is text" : " is a flags column; use HAS"));
            node.op = Condition::Op::Between;
            node.values.push_back(ParseValue(node.column, false));
            ExpectKeyword("AND");
            node.values.push_back(ParseValue(node.column, false));
            return node;
        }
        if (AcceptKeyword("LIKE"))
        {
            if (!text)
                Fail(Peek(), column.Name() + " is not text; LIKE needs a text column");
            const auto& pattern = Next();
            if (pattern.kind != Tk::String)
                Fail(pattern, "LIKE needs a quoted pattern");
            node.op = Condition::Op::Like;
            node.pattern = DecodeUtf8(pattern.text);
            return node;
        }
        if (node.negate)
            Fail(Peek(), "expected IN, BETWEEN or LIKE after NOT");
        if (AcceptKeyword("HAS"))
        {
            if (kind != Kind::Flags)
                Fail(Peek(), column.Name() + " is not a flags column");
            node.op = Condition::Op::Has;
            ParseFlagItem(node.column, node.flags);
            return node;
        }

        const auto& op = Peek();
        static constexpr std::string_view kCompare[] = { "=", "!=", "<>", "<", "<=", ">", ">=" };
        if (op.kind != Tk::Symbol || std::find(std::begin(kCompare), std::end(kCompare), op.text) == std::end(kCompare))
            Fail(op, "expected a comparison after " + column.Name());
        Next();
        node.compare = op.text == "<>" ? std::string("!=") : op.text;
        const auto equality = node.compare == "=" || node.compare == "!=";
        if (kind == Kind::Flags)
        {
            if (!equality)
                Fail(op, column.Name() + " is a flags column; use =, != or HAS");
            node.op = Condition::Op::FlagsEqual;
            node.negate = node.compare == "!=";
            node.flags = ParseFlagList(node.column, false);
            return node;
        }
        if (text && !equality)
            Fail(op, column.Name() + " is text: use =, != or LIKE");
        node.values.push_back(text ? ParseTextValue(node.column) : ParseValue(node.column, allowUnknown && equality));
        return node;
    }

    std::vector<Lexeme> lexemes_;
    std::size_t index_ = 0;
    const EditTable& table_;
    const Proto& proto_;
    Codepages codepages_;
    mutable std::map<std::size_t, std::vector<std::string>> dataUnknown_;
};

std::string KeyText(const EditTable& table, std::size_t row)
{
    const auto& proto = table.Schema();
    if (proto.key == kNoColumn)
        return "row " + std::to_string(row + 1);
    return proto.columns[proto.key].Name() + " " + table.FormatCell(row, proto.key);
}

double ColumnNumber(const EditTable& table, std::size_t row, std::size_t column)
{
    if (column == kItemLevel)
        return detail::ItemLevel(table, row);
    const auto& value = table.At(row)[column];
    return SchemaColumn(table.Schema(), column).kind == Kind::Real ? static_cast<double>(value.real) : static_cast<double>(value.number);
}

std::optional<double> SubTokenValue(const Expr& expr, const EditTable& table, std::size_t row)
{
    const auto& column = SchemaColumn(table.Schema(), expr.column);
    if (column.parent == kNoColumn)
        return std::nullopt;
    const auto* const group = column.subtypes->Group(table.At(row)[column.parent].number);
    if (!group)
        return std::nullopt;
    if (const auto index = group->Find(expr.text))
        return static_cast<double>(*index);
    return std::nullopt;
}

double Eval(const Expr& expr, const EditTable& table, std::size_t row)
{
    const auto arg = [&](std::size_t i) { return Eval(expr.args[i], table, row); };
    switch (expr.op)
    {
    case Expr::Op::Number:
        return expr.number;
    case Expr::Op::Column:
        return ColumnNumber(table, row, expr.column);
    case Expr::Op::SubToken:
        if (const auto value = SubTokenValue(expr, table, row))
            return *value;
        throw StatementError(expr.position, "\"" + expr.text + "\" is not a " + SchemaColumn(table.Schema(), expr.column).Name() + " of this row's parent type at " + KeyText(table, row));
    case Expr::Op::Add:
        return arg(0) + arg(1);
    case Expr::Op::Sub:
        return arg(0) - arg(1);
    case Expr::Op::Mul:
        return arg(0) * arg(1);
    case Expr::Op::Div:
    {
        const auto left = arg(0);
        const auto right = arg(1);
        if (right == 0)
            throw StatementError(expr.position, "division by zero at " + KeyText(table, row));
        return left / right;
    }
    case Expr::Op::Neg:
        return -arg(0);
    case Expr::Op::Min:
        return std::min(arg(0), arg(1));
    case Expr::Op::Max:
        return std::max(arg(0), arg(1));
    case Expr::Op::Round:
        return std::round(arg(0));
    case Expr::Op::Floor:
        return std::floor(arg(0));
    case Expr::Op::Ceil:
        return std::ceil(arg(0));
    case Expr::Op::Text:
    case Expr::Op::Unknown:
        break;
    }
    throw StatementError(expr.position, "expected a number");
}

const std::string& TextOf(const Expr& expr, const EditTable& table, std::size_t row)
{
    return expr.op == Expr::Op::Column ? table.At(row)[expr.column].text : expr.text;
}

bool CompareNumbers(double left, double right, std::string_view op)
{
    if (op == "=")
        return left == right;
    if (op == "!=")
        return left != right;
    if (op == "<")
        return left < right;
    if (op == "<=")
        return left <= right;
    if (op == ">")
        return left > right;
    return left >= right;
}

bool CompareValue(const Condition& node, const Expr& value, std::string_view op, const EditTable& table, std::size_t row)
{
    const auto& column = SchemaColumn(table.Schema(), node.column);
    if (IsTextKind(column.kind))
    {
        const auto equal = table.At(row)[node.column].text == TextOf(value, table, row);
        return op == "=" ? equal : !equal;
    }
    if (value.op == Expr::Op::Unknown)
    {
        const auto* const unknown = table.UnknownAt(row, node.column);
        const auto equal = unknown && !unknown->empty() && unknown->front() == value.text;
        return op == "=" ? equal : !equal;
    }
    if (value.op == Expr::Op::SubToken)
    {
        const auto token = SubTokenValue(value, table, row);
        if (!token)
            return op == "!=";
        return CompareNumbers(ColumnNumber(table, row, node.column), *token, op);
    }
    if (column.kind == Kind::Real)
        return CompareNumbers(table.At(row)[node.column].real, static_cast<float>(Eval(value, table, row)), op);
    return CompareNumbers(ColumnNumber(table, row, node.column), Eval(value, table, row), op);
}

bool SameNames(Unknown a, Unknown b)
{
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b;
}

// Values are int64; casting a double at or past 2^63 is undefined.
std::int64_t ToInteger(double value)
{
    if (value >= 9223372036854775807.0)
        return std::numeric_limits<std::int64_t>::max();
    if (value <= -9223372036854775807.0)
        return std::numeric_limits<std::int64_t>::min();
    return static_cast<std::int64_t>(value);
}

struct Computed
{
    Value value;
    Unknown unknown;
    bool clamped = false;
};

double Checked(double value, const Assignment& assignment, const EditTable& table, std::size_t row)
{
    if (std::isnan(value))
        throw StatementError(assignment.position, SchemaColumn(table.Schema(), assignment.column).Name() + " is not a number at " + KeyText(table, row));
    return value;
}

Computed Assign(const Assignment& assignment, const EditTable& table, std::size_t row)
{
    const auto& column = SchemaColumn(table.Schema(), assignment.column);
    Computed out;
    out.value = table.At(row)[assignment.column];
    if (const auto* const unknown = table.UnknownAt(row, assignment.column))
        out.unknown = *unknown;
    const auto addName = [&out](const std::string& name) {
        if (std::find(out.unknown.begin(), out.unknown.end(), name) == out.unknown.end())
            out.unknown.push_back(name);
    };
    switch (column.kind)
    {
    case Kind::Text:
    case Kind::LocaleName:
        out.value.text = TextOf(assignment.value, table, row);
        break;
    case Kind::Flags:
    {
        auto bits = static_cast<std::uint64_t>(out.value.number);
        if (assignment.mode == Assignment::Mode::FlagsReplace)
        {
            bits = assignment.replace.bits;
            for (const auto& name : assignment.replace.unknown)
                addName(name);
        }
        for (const auto& [op, item] : assignment.edits)
        {
            if (op == '+')
            {
                bits |= item.bits;
                for (const auto& name : item.unknown)
                    addName(name);
            }
            else
            {
                bits &= ~item.bits;
                for (const auto& name : item.unknown)
                    out.unknown.erase(std::remove(out.unknown.begin(), out.unknown.end(), name), out.unknown.end());
            }
        }
        out.value.number = static_cast<std::int64_t>(bits);
        break;
    }
    case Kind::Enum:
    case Kind::SubType:
        if (assignment.value.op == Expr::Op::Unknown)
        {
            out.value.number = column.kind == Kind::Enum ? NoneValue(column.style) : -1;
            out.unknown = { assignment.value.text };
        }
        else
        {
            out.value.number = ToInteger(std::round(Checked(Eval(assignment.value, table, row), assignment, table, row)));
            out.unknown.clear();
        }
        break;
    case Kind::Real:
    {
        auto value = Checked(Eval(assignment.value, table, row), assignment, table, row);
        const auto range = LeafRange(table.Schema(), assignment.column);
        const auto min = range ? range->min : -static_cast<double>(std::numeric_limits<float>::max());
        const auto max = range ? range->max : static_cast<double>(std::numeric_limits<float>::max());
        if (value < min || value > max)
        {
            value = std::clamp(value, min, max);
            out.clamped = true;
        }
        out.value.real = static_cast<float>(value);
        break;
    }
    case Kind::Number:
    case Kind::VnumRange:
    {
        auto value = std::round(Checked(Eval(assignment.value, table, row), assignment, table, row));
        const auto range = LeafRange(table.Schema(), assignment.column);
        const auto min = range ? range->min : -9223372036854775807.0;
        const auto max = range ? range->max : 9223372036854775807.0;
        if (value < min || value > max)
        {
            value = std::clamp(value, min, max);
            out.clamped = true;
        }
        out.value.number = ToInteger(value);
        break;
    }
    }
    return out;
}

// Whether the txt can name an enum or subtype number; anything else would be written as a bare
// number the server may misread (a byte RANK of 255 reads as "none").
bool Named(const Column& column, std::int64_t value, std::int64_t parent)
{
    if (column.kind == Kind::Enum)
        return IsNoneValue(*column.tokens, column.style, value) || (value - column.style.base >= 0 && value - column.style.base < static_cast<std::int64_t>(column.tokens->Size()));
    // The txt writes "0" for a subtype whose type is none, and for a type without subtypes.
    const auto* const group = IsNoneValue(TokenStyle{}, parent) ? nullptr : column.subtypes->Group(parent);
    if (!group)
        return value == 0 || IsNoneValue(TokenStyle{}, value);
    return IsNoneValue(TokenStyle{}, value) || (value >= 0 && value < static_cast<std::int64_t>(group->Size()));
}

bool Match(const Condition& node, const EditTable& table, std::size_t row, const Codepages& codepages)
{
    switch (node.op)
    {
    case Condition::Op::And:
        for (const auto& child : node.children)
            if (!Match(child, table, row, codepages))
                return false;
        return true;
    case Condition::Op::Or:
        for (const auto& child : node.children)
            if (Match(child, table, row, codepages))
                return true;
        return false;
    case Condition::Op::Not:
        return !Match(node.children.front(), table, row, codepages);
    case Condition::Op::Compare:
        return CompareValue(node, node.values.front(), node.compare, table, row);
    case Condition::Op::In:
    {
        auto found = false;
        for (const auto& value : node.values)
            found = found || CompareValue(node, value, "=", table, row);
        return found != node.negate;
    }
    case Condition::Op::Between:
    {
        const auto found = CompareValue(node, node.values[0], ">=", table, row) && CompareValue(node, node.values[1], "<=", table, row);
        return found != node.negate;
    }
    case Condition::Op::Has:
    {
        const auto bits = static_cast<std::uint64_t>(table.At(row)[node.column].number);
        const auto* const unknown = table.UnknownAt(row, node.column);
        if (!node.flags.unknown.empty())
            return unknown && std::find(unknown->begin(), unknown->end(), node.flags.unknown.front()) != unknown->end();
        if (node.flags.bits == 0)
            return bits == 0 && !unknown;
        return (bits & node.flags.bits) == node.flags.bits;
    }
    case Condition::Op::FlagsEqual:
    {
        const auto bits = static_cast<std::uint64_t>(table.At(row)[node.column].number);
        const auto* const unknown = table.UnknownAt(row, node.column);
        const auto equal = bits == node.flags.bits && SameNames(unknown ? *unknown : Unknown{}, node.flags.unknown);
        return equal != node.negate;
    }
    case Condition::Op::Like:
    {
        const auto& column = SchemaColumn(table.Schema(), node.column);
        const auto text = DecodeUtf8(DecodeToUtf8(table.At(row)[node.column].text, codepages.For(column.kind)));
        return Like(text, node.pattern) != node.negate;
    }
    }
    return false;
}

}

}

std::string StatementProto(std::string_view text, std::size_t* position)
{
    const auto lexemes = detail::Lex(text);
    if (lexemes.empty() || lexemes[0].kind != detail::Tk::Ident || !detail::EqualsNoCase(lexemes[0].text, "UPDATE"))
        throw StatementError(lexemes.empty() ? 1 : lexemes[0].position, "expected UPDATE");
    if (lexemes.size() < 2 || lexemes[1].kind != detail::Tk::Ident)
        throw StatementError(lexemes.size() < 2 ? 1 : lexemes[1].position, "expected a proto name");
    if (position)
        *position = lexemes[1].position;
    auto name = detail::LowerText(lexemes[1].text);
    if (name.size() > 6 && name.ends_with("_proto"))
        name.resize(name.size() - 6);
    return name;
}

Filter::Filter(std::string_view condition, const EditTable& table, const Codepages& codepages)
    : condition_(detail::Parser(condition, table, codepages).ParseFilter())
    , codepages_(codepages)
{
}

bool Filter::Match(const EditTable& table, std::size_t row) const
{
    return !condition_ || detail::Match(*condition_, table, row, codepages_);
}

Update::Update(std::string_view statement, const EditTable& table, const Codepages& codepages)
    : plan_(detail::Parser(statement, table, codepages).ParseUpdate())
    , codepages_(codepages)
{
}

std::size_t Update::AssignmentCount() const noexcept
{
    return plan_->assignments.size();
}

Preview Update::Plan(const EditTable& table, const std::vector<char>* scope) const
{
    Preview preview;
    std::vector<detail::Computed> computed;
    for (std::size_t row = 0; row < table.Size(); ++row)
    {
        if (table.Deleted(row) || (scope && (row >= scope->size() || !(*scope)[row])))
            continue;
        if (plan_->where && !detail::Match(*plan_->where, table, row, codepages_))
            continue;
        ++preview.rowsMatched;
        // Every right-hand side sees the row as it was before this statement.
        computed.clear();
        for (const auto& assignment : plan_->assignments)
            computed.push_back(detail::Assign(assignment, table, row));
        for (std::size_t i = 0; i < computed.size(); ++i)
        {
            const auto& assignment = plan_->assignments[i];
            const auto& column = detail::SchemaColumn(table.Schema(), assignment.column);
            if ((column.kind != Kind::Enum && column.kind != Kind::SubType) || !computed[i].unknown.empty() || computed[i].value == table.At(row)[assignment.column])
                continue;
            // A subtype is checked against its type as this statement leaves it.
            auto parent = column.parent == kNoColumn ? NoneValue(TokenStyle{}) : table.At(row)[column.parent].number;
            for (std::size_t j = 0; j < computed.size(); ++j)
                if (column.parent != kNoColumn && plan_->assignments[j].column == column.parent)
                    parent = computed[j].value.number;
            const auto value = computed[i].value.number;
            if (!detail::Named(column, value, parent))
                throw StatementError(assignment.position, column.Name() + " has no token for " + std::to_string(value) + " at " + detail::KeyText(table, row));
        }
        for (std::size_t i = 0; i < computed.size(); ++i)
        {
            const auto column = plan_->assignments[i].column;
            Change change;
            change.row = row;
            change.column = column;
            change.before = table.At(row)[column];
            if (const auto* const unknown = table.UnknownAt(row, column))
                change.unknownBefore = *unknown;
            change.after = std::move(computed[i].value);
            change.unknownAfter = std::move(computed[i].unknown);
            change.clamped = computed[i].clamped;
            if (change.before == change.after && change.unknownBefore == change.unknownAfter)
                continue;
            preview.clampedCount += change.clamped ? 1 : 0;
            preview.changes.push_back(std::move(change));
        }
    }
    return preview;
}

void Update::Apply(EditTable& table, const Preview& preview) const
{
    table.Begin();
    try
    {
        for (const auto& change : preview.changes)
        {
            table.Set(change.row, change.column, change.after);
            const auto* const unknown = table.UnknownAt(change.row, change.column);
            if ((unknown ? *unknown : Unknown{}) != change.unknownAfter)
                table.SetUnknown(change.row, change.column, change.unknownAfter);
        }
    }
    catch (...)
    {
        table.Commit();
        throw;
    }
    table.Commit();
}


bool HasItemLevel(const Proto& proto)
{
    return !detail::LevelLimits(proto).empty();
}

std::int64_t ItemLevel(const EditTable& table, std::size_t row)
{
    return static_cast<std::int64_t>(detail::ItemLevel(table, row));
}

std::vector<StatementExample> StatementExamples(const EditTable& table, const Codepages& codepages)
{
    // Written with the classic txt labels; a profile that names a column otherwise drops the example.
    static const std::vector<StatementExample> kExamples = {
        { "UPDATE item SET GOLD = GOLD * 1.3 WHERE GOLD != 0", "shop price +30%, items that have one" },
        { "UPDATE item SET VALUE1 = VALUE1 * 1.1, VALUE2 = VALUE2 * 1.1, VALUE3 = VALUE3 * 1.1, VALUE4 = VALUE4 * 1.1, VALUE5 = VALUE5 * 1.1 WHERE ITEM_TYPE = ITEM_WEAPON",
            "weapons +10%: magic attack (VALUE1-2), attack (VALUE3-4) and the bonus added to both (VALUE5)" },
        { "UPDATE item SET VALUE1 = VALUE1 + 5, VALUE5 = VALUE5 + 1 WHERE ITEM_TYPE = ITEM_ARMOR AND SUB_TYPE = ARMOR_BODY",
            "body armours: their defence values VALUE1 +5 and VALUE5 +1" },
        { "UPDATE item SET VALUE0 = 0, VALUE1 = 0, VALUE2 = 0, VALUE3 = 0, VALUE4 = 0, VALUE5 = 0 WHERE VNUM BETWEEN 100 AND 109",
            "clear VALUE0-VALUE5 of vnums 100-109 (change the range)" },
        { "UPDATE item SET LIMIT_VALUE0 = LIMIT_VALUE0 - 5 WHERE LIMIT_TYPE0 = LEVEL AND LIMIT_VALUE0 >= 30",
            "level requirement -5 for items of level 30 and up (when the first limit is the level)" },
        { "UPDATE item SET GOLD = GOLD * 2 WHERE LEVEL >= 75", "items of level 75 and up cost twice as much (LEVEL is the item's level limit)" },
        { "UPDATE item SET ANTI_FLAG = ANTI_FLAG + ANTI_SELL WHERE ITEM_TYPE = ITEM_QUEST", "quest items can't be sold to shops" },
        { "UPDATE mob SET EXP = EXP * 1.3 WHERE LEVEL >= 50", "EXP +30% for mobs of level 50 and up" },
        { "UPDATE mob SET GOLD_MIN = GOLD_MIN * 2, GOLD_MAX = GOLD_MAX * 2 WHERE RANK IN (BOSS, KING)", "bosses and kings drop twice the gold" },
        { "UPDATE mob SET MAX_HP = MAX_HP * 1.5 WHERE RANK = BOSS", "bosses +50% HP" },
        { "UPDATE mob SET AI_FLAG = AI_FLAG + AGGR WHERE LEVEL >= 90", "mobs of level 90 and up attack first" },
    };
    std::vector<StatementExample> out;
    for (const auto& example : kExamples)
    {
        if (StatementProto(example.statement) != table.Schema().name)
            continue;
        try
        {
            Update(example.statement, table, codepages);
            out.push_back(example);
        }
        catch (const StatementError&)
        {
        }
    }
    return out;
}

}
