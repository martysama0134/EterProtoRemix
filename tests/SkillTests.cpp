#include <doctest/doctest.h>

#include "Skill.h"

#include <eterproto/File.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <vector>

using eterproto::app::SkillFile;

namespace {

class TempHome
{
public:
    TempHome()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("eterproto_skill_" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~TempHome() { std::filesystem::remove_all(path_); }
    const std::filesystem::path& Path() const { return path_; }

private:
    std::filesystem::path path_;
};

constexpr std::string_view kSkillText = "---\nname: eterproto\ndescription: d\n---\n";

std::string FrontMatter(const std::string& text)
{
    return text.substr(0, text.find("\n---\n", 4) + 1);
}

}

TEST_CASE("The rendered skill has a portable frontmatter stamped with the version")
{
    const auto text = eterproto::app::RenderSkill(eterproto::app::SkillSource());
    CHECK(text.starts_with("---\nname: eterproto\ndescription: "));
    const auto front = FrontMatter(text);
    CHECK(front.ends_with(std::string("metadata:\n  version: \"") + ETERPROTO_VERSION + "\"\n"));
    CHECK(front.find("user-invocable") == std::string::npos);
    CHECK(text.find("Executable:") == std::string::npos);
    CHECK(text.find('\r') == std::string::npos);
}

TEST_CASE("A global skill names the exe after the frontmatter")
{
    const std::filesystem::path exe = L"C:\\Tools\\EterProto\\eterproto-cli.exe";
    const auto text = eterproto::app::RenderSkill("---\r\nname: eterproto\r\ndescription: d\r\n---\r\n\r\n# Body\r\n", &exe);
    CHECK(text == "---\nname: eterproto\ndescription: d\nmetadata:\n  version: \"" ETERPROTO_VERSION "\"\n---\n"
                  "\nExecutable: `C:\\Tools\\EterProto\\eterproto-cli.exe` (use this full path if `eterproto-cli` is not on PATH).\n"
                  "\n# Body\n");
    CHECK_THROWS(eterproto::app::RenderSkill("# no frontmatter\n"));
}

TEST_CASE("install writes .agents always and other agent folders only when they exist")
{
    const TempHome home;
    std::filesystem::create_directories(home.Path() / ".claude");
    std::filesystem::create_directories(home.Path() / ".kiro");

    const auto written = eterproto::app::InstallSkill(home.Path(), "skill text");

    const std::vector<std::filesystem::path> expected = {
        SkillFile(home.Path() / ".agents"),
        SkillFile(home.Path() / ".claude"),
        SkillFile(home.Path() / ".kiro"),
    };
    CHECK(written == expected);
    CHECK(expected[1] == home.Path() / ".claude" / "skills" / "eterproto" / "SKILL.md");
    for (const auto& path : expected)
        CHECK(eterproto::ReadFile(path) == "skill text");
    CHECK_FALSE(std::filesystem::exists(home.Path() / ".cline"));
    CHECK_FALSE(std::filesystem::exists(home.Path() / ".junie"));
}

TEST_CASE("uninstall leaves a SKILL.md that is not the eterproto skill")
{
    const TempHome home;
    const auto foreign = SkillFile(home.Path() / ".agents");
    std::filesystem::create_directories(foreign.parent_path());
    eterproto::WriteFile(foreign, "---\nname: my-own\n---\n");
    std::filesystem::create_directories(SkillFile(home.Path() / ".claude").parent_path());

    CHECK(eterproto::app::UninstallSkill(home.Path()).empty());
    CHECK(std::filesystem::exists(foreign));
    // An empty skill folder that held no skill is not ours to remove either.
    CHECK(std::filesystem::is_directory(SkillFile(home.Path() / ".claude").parent_path()));
}

TEST_CASE("uninstall removes the other copies when one cannot be removed, then reports it")
{
    const TempHome home;
    std::filesystem::create_directories(home.Path() / ".claude");
    eterproto::app::InstallSkill(home.Path(), kSkillText);
    const auto locked = SkillFile(home.Path() / ".agents");
    {
        // An open stream shares read and write but not delete.
        std::ifstream open(locked);
        CHECK_THROWS_WITH(eterproto::app::UninstallSkill(home.Path()), doctest::Contains("cannot remove"));
    }
    CHECK(std::filesystem::exists(locked));
    CHECK_FALSE(std::filesystem::exists(SkillFile(home.Path() / ".claude")));
}

TEST_CASE("uninstall removes every copy, keeps folders holding other files and can run twice")
{
    const TempHome home;
    std::filesystem::create_directories(home.Path() / ".claude");
    eterproto::app::InstallSkill(home.Path(), kSkillText);
    const auto shared = SkillFile(home.Path() / ".agents");
    eterproto::WriteFile(shared.parent_path() / "notes.md", "mine");

    const auto removed = eterproto::app::UninstallSkill(home.Path());

    CHECK(removed == std::vector<std::filesystem::path>{ shared, SkillFile(home.Path() / ".claude") });
    CHECK(std::filesystem::exists(shared.parent_path() / "notes.md"));
    CHECK_FALSE(std::filesystem::exists(SkillFile(home.Path() / ".claude").parent_path()));
    CHECK(std::filesystem::is_directory(home.Path() / ".claude" / "skills"));
    CHECK(eterproto::app::UninstallSkill(home.Path()).empty());
}
