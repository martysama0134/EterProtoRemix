#include "Settings.h"

#include <eterproto/File.h>
#include <eterproto/Json.h>

#include <windows.h>
#include <shlobj.h>

#include <algorithm>

namespace eterproto::gui {
namespace {

constexpr std::size_t kRecent = 10;
constexpr std::size_t kHistory = 50;

std::string Escape(const std::string& text)
{
    std::string out = "\"";
    for (const auto c : text)
    {
        switch (c)
        {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20)
            {
                char buffer[8];
                std::snprintf(buffer, sizeof buffer, "\\u%04x", c);
                out += buffer;
            }
            else
                out += c;
        }
    }
    return out + "\"";
}

void ReadList(const Json& document, const char* name, std::vector<std::string>& target, std::size_t limit)
{
    const auto* const list = document.Find(name);
    if (!list || !list->IsArray())
        return;
    for (const auto& item : list->Items())
        if (item.IsString() && target.size() < limit)
            target.push_back(item.String());
}

void Push(std::vector<std::string>& list, const std::string& value, std::size_t limit)
{
    list.erase(std::remove(list.begin(), list.end(), value), list.end());
    list.insert(list.begin(), value);
    if (list.size() > limit)
        list.resize(limit);
}

bool g_storageDisabled = false;

}

void Settings::DisableStorage()
{
    g_storageDisabled = true;
}

std::filesystem::path Settings::Folder()
{
    if (g_storageDisabled)
        return {};
    PWSTR appData = nullptr;
    std::filesystem::path folder;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData)))
        folder = std::filesystem::path(appData) / L"EterProto";
    CoTaskMemFree(appData);
    return folder;
}

Settings Settings::Load()
{
    Settings settings;
    const auto folder = Folder();
    if (folder.empty())
        return settings;
    const auto content = ReadFile(folder / L"eterproto-gui.json");
    if (!content)
        return settings;
    try
    {
        const auto document = Json::Parse(*content);
        if (!document.IsObject())
            return settings;
        ReadList(document, "recent", settings.recent, kRecent);
        ReadList(document, "history", settings.history, kHistory);
        if (const auto* const profiles = document.Find("recent_profiles"); profiles && profiles->IsObject())
            for (const auto& [recentFolder, profile] : profiles->Members())
                if (profile.IsString() && std::find(settings.recent.begin(), settings.recent.end(), recentFolder) != settings.recent.end())
                    settings.recentProfiles[recentFolder] = profile.String();
        if (const auto* const countries = document.Find("recent_countries"); countries && countries->IsObject())
            for (const auto& [recentFolder, country] : countries->Members())
                if (country.IsString() && std::find(settings.recent.begin(), settings.recent.end(), recentFolder) != settings.recent.end())
                    settings.recentCountries[recentFolder] = country.String();
        if (const auto* const width = document.Find("width"); width && width->IsInteger())
            settings.width = static_cast<int>(std::clamp<std::int64_t>(width->Integer(), 640, 10000));
        if (const auto* const height = document.Find("height"); height && height->IsInteger())
            settings.height = static_cast<int>(std::clamp<std::int64_t>(height->Integer(), 480, 10000));
        if (const auto* const maximized = document.Find("maximized"); maximized && maximized->IsBool())
            settings.maximized = maximized->Bool();
        if (const auto* const panel = document.Find("edit_panel"); panel && panel->IsBool())
            settings.editPanel = panel->Bool();
        if (const auto* const korean = document.Find("korean_names"); korean && korean->IsBool())
            settings.koreanNames = korean->Bool();
        if (const auto* const theme = document.Find("theme"); theme && theme->IsString())
            settings.theme = theme->String();
    }
    catch (const std::exception&)
    {
        // A broken settings file only loses the GUI's preferences.
    }
    return settings;
}

void Settings::Save() const
{
    const auto folder = Folder();
    if (folder.empty())
        return;
    std::error_code ignored;
    std::filesystem::create_directories(folder, ignored);
    std::string out = "{\n  \"width\": " + std::to_string(width) + ",\n  \"height\": " + std::to_string(height) + ",\n  \"maximized\": " + (maximized ? "true" : "false")
        + ",\n  \"edit_panel\": " + (editPanel ? "true" : "false") + ",\n  \"korean_names\": " + (koreanNames ? "true" : "false")
        + ",\n  \"theme\": " + Escape(theme) + ",\n";
    const auto list = [&out](const char* name, const std::vector<std::string>& items, bool last) {
        out += std::string("  \"") + name + "\": [";
        for (std::size_t i = 0; i < items.size(); ++i)
            out += (i ? ",\n    " : "\n    ") + Escape(items[i]);
        out += items.empty() ? "]" : "\n  ]";
        out += last ? "\n" : ",\n";
    };
    list("recent", recent, false);
    out += "  \"recent_profiles\": {";
    auto first = true;
    for (const auto& [recentFolder, profile] : recentProfiles)
    {
        out += (first ? "\n    " : ",\n    ") + Escape(recentFolder) + ": " + Escape(profile);
        first = false;
    }
    out += first ? "},\n" : "\n  },\n";
    out += "  \"recent_countries\": {";
    first = true;
    for (const auto& [recentFolder, country] : recentCountries)
    {
        out += (first ? "\n    " : ",\n    ") + Escape(recentFolder) + ": " + Escape(country);
        first = false;
    }
    out += first ? "},\n" : "\n  },\n";
    list("history", history, true);
    out += "}\n";
    WriteFile(folder / L"eterproto-gui.json", out);
}

void Settings::AddRecent(const std::string& path, const std::string& profile)
{
    Push(recent, path, kRecent);
    if (!profile.empty())
        recentProfiles[path] = profile;
    std::erase_if(recentProfiles, [&](const auto& entry) { return std::find(recent.begin(), recent.end(), entry.first) == recent.end(); });
    std::erase_if(recentCountries, [&](const auto& entry) { return std::find(recent.begin(), recent.end(), entry.first) == recent.end(); });
}

void Settings::RemoveRecent(const std::string& path)
{
    std::erase(recent, path);
    recentProfiles.erase(path);
    recentCountries.erase(path);
}

void Settings::ClearRecent()
{
    recent.clear();
    recentProfiles.clear();
    recentCountries.clear();
}

void Settings::AddHistory(const std::string& statement)
{
    Push(history, statement, kHistory);
}

}
