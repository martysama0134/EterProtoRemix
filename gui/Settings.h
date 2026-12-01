#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace eterproto::gui {

// %APPDATA%\EterProto\eterproto-gui.json; imgui.ini (table columns) lives next to it.
struct Settings
{
    std::vector<std::string> recent;    // UTF-8 paths of folders and single files, newest first
    std::map<std::string, std::string> recentProfiles; // folder or file -> the profile it last opened with
    std::map<std::string, std::string> recentCountries; // folder -> the country shown as LOCALE_NAME ("" = root names)
    std::vector<std::string> history;   // statements, newest first
    int width = 1400;
    int height = 860;
    bool maximized = false;
    bool koreanNames = true;  // NAME read as Korean (949); off: in LOCALE_NAME's code page (servers that put no Korean there)
    bool editPanel = false;             // the row editor on the right; cells are edited in the grid either way
    std::string theme = "auto";         // Theme::id, or "auto" (follows Windows' light / dark)

    // Empty when there is nowhere to keep settings, or after DisableStorage().
    static std::filesystem::path Folder();
    // Test runs: Load returns defaults and Save writes nothing, so the user's settings stay as they are.
    static void DisableStorage();
    static Settings Load();
    void Save() const;

    void AddRecent(const std::string& path, const std::string& profile = {});
    void RemoveRecent(const std::string& path);
    void ClearRecent();
    void AddHistory(const std::string& statement);
};

}
