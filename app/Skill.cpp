#include "Skill.h"

#include <eterproto/File.h>

#include <stdexcept>
#include <system_error>

namespace eterproto::app {
namespace {

constexpr unsigned char kSkill[] = {
#include "SkillText.inc"
};

// .agents is the shared folder; these agents don't read it, so they get a copy when they are installed.
constexpr const char* kAgentDirs[] = { ".claude", ".cline", ".kiro", ".junie" };

}

std::string_view SkillSource()
{
    return { reinterpret_cast<const char*>(kSkill), sizeof(kSkill) };
}

std::string RenderSkill(std::string_view source, const std::filesystem::path* exe)
{
    std::string text;
    text.reserve(source.size() + 256);
    for (const auto c : source)
        if (c != '\r')
            text += c;
    const auto close = text.starts_with("---\n") ? text.find("\n---\n", 3) : std::string::npos;
    if (close == std::string::npos)
        throw std::runtime_error("the agent skill has no YAML frontmatter");

    auto out = text.substr(0, close + 1);
    out += "metadata:\n  version: \"" ETERPROTO_VERSION "\"\n---\n";
    if (exe)
        out += "\nExecutable: `" + PathToUtf8(*exe) + "` (use this full path if `eterproto-cli` is not on PATH).\n";
    out += text.substr(close + 5);
    return out;
}

std::filesystem::path SkillFile(const std::filesystem::path& agentDir)
{
    return agentDir / "skills" / "eterproto" / "SKILL.md";
}

std::vector<std::filesystem::path> InstallSkill(const std::filesystem::path& home, std::string_view content)
{
    std::vector<std::filesystem::path> targets{ SkillFile(home / ".agents") };
    std::error_code ec;
    for (const auto* const dir : kAgentDirs)
        if (std::filesystem::is_directory(home / dir, ec))
            targets.push_back(SkillFile(home / dir));

    for (const auto& target : targets)
    {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (!WriteFile(target, content))
            throw std::runtime_error("cannot write " + PathToUtf8(target));
    }
    return targets;
}

std::vector<std::filesystem::path> UninstallSkill(const std::filesystem::path& home)
{
    std::vector<std::filesystem::path> removed;
    std::vector<std::filesystem::path> dirs{ home / ".agents" };
    for (const auto* const dir : kAgentDirs)
        dirs.push_back(home / dir);

    std::string failed;
    for (const auto& dir : dirs)
    {
        const auto file = SkillFile(dir);
        // Only a file this tool wrote: a user's own skill folder may be named eterproto too.
        const auto text = ReadFile(file);
        if (!text || !text->starts_with("---\nname: eterproto\n"))
            continue;
        std::error_code ec;
        if (!std::filesystem::remove(file, ec))
        {
            failed += (failed.empty() ? "cannot remove " : ", ") + PathToUtf8(file) + " (" + ec.message() + ")";
            continue;
        }
        removed.push_back(file);
        // Fails, and keeps the folder, when it holds anything else.
        std::filesystem::remove(file.parent_path(), ec);
    }
    if (!failed.empty())
        throw std::runtime_error(failed);
    return removed;
}

}
