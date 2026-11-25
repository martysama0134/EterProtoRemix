#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace eterproto::app {

// package/eterproto.skill.md, compiled in so install-skill works from a bare exe.
std::string_view SkillSource();

// The skill with LF line ends, a metadata.version field and, when exe is given, a line naming the
// exe for agents that run without it on PATH. Throws when the source has no YAML frontmatter.
std::string RenderSkill(std::string_view source, const std::filesystem::path* exe = nullptr);

// <agentDir>/skills/eterproto/SKILL.md
std::filesystem::path SkillFile(const std::filesystem::path& agentDir);

// Writes the skill to <home>/.agents (read by Codex, Gemini CLI, Copilot, Cursor, OpenCode, Zed...) and to
// .claude, .cline, .kiro and .junie when that folder already exists. Returns the files written.
std::vector<std::filesystem::path> InstallSkill(const std::filesystem::path& home, std::string_view content);

// Removes every copy InstallSkill can write (a SKILL.md whose frontmatter starts with "name: eterproto"); a skill
// folder holding other files is kept. Tries every copy, then throws if one could not be removed. Returns the files removed.
std::vector<std::filesystem::path> UninstallSkill(const std::filesystem::path& home);

}
