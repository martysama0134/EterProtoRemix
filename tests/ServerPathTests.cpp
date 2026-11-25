#include <doctest/doctest.h>

#include <eterproto/File.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

bool IsWordChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

std::string StripComments(std::string_view text)
{
    std::string code;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text.substr(i, 2) == "//")
            i = std::min(text.find('\n', i), text.size()) - 1;
        else if (text.substr(i, 2) == "/*")
            i = std::min(text.find("*/", i), text.size() - 2) + 1;
        else
            code += text[i];
    }
    return code;
}

// MSVC /we4530 rejects try/catch without unwind semantics but accepts a bare throw; clang -fno-exceptions rejects both.
std::vector<std::string> ForbiddenWords(std::string_view text)
{
    std::vector<std::string> found;
    const auto code = StripComments(text);
    for (const auto word : { "throw", "try", "catch", "typeid", "dynamic_cast" })
    {
        const std::string_view needle(word);
        for (auto at = code.find(needle); at != std::string::npos; at = code.find(needle, at + 1))
        {
            const auto before = at == 0 ? ' ' : code[at - 1];
            const auto after = at + needle.size() < code.size() ? code[at + needle.size()] : ' ';
            if (!IsWordChar(before) && !IsWordChar(after))
                found.emplace_back(word);
        }
    }
    return found;
}

}

TEST_CASE("The forbidden-word scan finds code and skips comments")
{
    CHECK(ForbiddenWords("int f() { throw 1; }") == std::vector<std::string>{ "throw" });
    CHECK(ForbiddenWords("// may throw\n/* try */ int throws = 0; auto x = typeid(int);") == std::vector<std::string>{ "typeid" });
}

TEST_CASE("Headers reachable from Server.h and the generated header stay exception-free")
{
    const auto root = std::filesystem::path(ETERPROTO_FIXTURE).parent_path().parent_path().parent_path();
    std::vector<std::filesystem::path> files;
    for (const auto* const name : { "Text.h", "Context.h", "Tokens.h", "Row.h", "Model.h", "TextRow.h", "RuleRun.h", "Server.h" })
        files.push_back(root / "include" / "eterproto" / name);
    files.emplace_back(ETERPROTO_GEN_HEADER);

    for (const auto& file : files)
    {
        const auto text = eterproto::ReadFile(file);
        REQUIRE_MESSAGE(text, file.string());
        CHECK_MESSAGE(ForbiddenWords(*text).empty(), file.string());
    }
}
