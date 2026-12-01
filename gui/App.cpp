#include "App.h"

#include "EditPanel.h"
#include "Flags.h"
#include "CellEdit.h"
#include "Fonts.h"
#include "Icons.h"
#include "GridView.h"
#include "IssuesPanel.h"
#include "Theme.h"

#include "ClipboardTsv.h"
#include "Config.h"
#include "DuplicateRows.h"
#include "Locales.h"
#include "Subprocess.h"
#include "Commands.h"
#include "Migrate.h"
#include "MultiCountry.h"
#include "NewWorkspace.h"
#include "ProtoFiles.h"
#include "RunProto.h"
#include "Workspace.h"
#include "WriteSettings.h"
#include "WorkspaceConfig.h"

#include <eterproto/File.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <shobjidl.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace eterproto::gui {
namespace {

// ro and romania: 1250 with ș ț written as ş ţ.
bool IsRomanian(std::string_view country)
{
    const auto* const locale = app::FindLocale(country);
    return locale && locale->code == "ro";
}

std::optional<std::filesystem::path> RunDialog(HWND owner, bool folders, const wchar_t* title)
{
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        return std::nullopt;
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | (folders ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
    dialog->SetTitle(title);
    if (!folders)
    {
        // Packed protos have any name and no extension.
        const COMDLG_FILTERSPEC filter[] = { { L"All files", L"*.*" }, { L"Text files (*.txt)", L"*.txt" } };
        dialog->SetFileTypes(2, filter);
    }
    std::optional<std::filesystem::path> result;
    if (SUCCEEDED(dialog->Show(owner)))
    {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item)))
        {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
            {
                result = std::filesystem::path(path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dialog->Release();
    return result;
}

std::wstring Widen(const std::string& utf8)
{
    if (utf8.empty())
        return {};
    const auto size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), size);
    return wide;
}

std::vector<std::size_t> DisplayColumns(const Proto& proto)
{
    std::vector<std::size_t> columns;
    if (proto.key != kNoColumn)
        columns.push_back(proto.key);
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
        if (i != proto.key && (proto.columns[i].InText() || proto.columns[i].kind == Kind::LocaleName))
            columns.push_back(i);
    return columns;
}

}

namespace {

std::vector<std::filesystem::path> g_picks;

std::optional<std::filesystem::path> QueuedPick()
{
    if (g_picks.empty())
        return std::nullopt;
    auto path = std::move(g_picks.front());
    g_picks.erase(g_picks.begin());
    return path;
}

}

void QueuePick(std::filesystem::path path)
{
    g_picks.push_back(std::move(path));
}

std::optional<std::filesystem::path> PickFolder(HWND owner, const wchar_t* title)
{
    if (auto queued = QueuedPick())
        return queued;
    return RunDialog(owner, true, title);
}

std::optional<std::filesystem::path> PickFile(HWND owner, const wchar_t* title)
{
    if (auto queued = QueuedPick())
        return queued;
    return RunDialog(owner, false, title);
}

App::App(Settings& settings, HWND window)
    : settings_(settings)
    , window_(window)
{
    UpdateTitle();
}

ProtoTab* App::ActiveTab()
{
    return active_ < tabs_.size() ? &tabs_[active_] : nullptr;
}

void App::ShowError(std::string message)
{
    error_ = std::move(message);
    openError_ = true;
}

bool App::RequestClose()
{
    if (allowClose_)
        return true;
    if (EditPanelEditing() || GridEditing())
    {
        // Let the field being edited commit first; the frame decides.
        ImGui::ClearActiveID();
        closeAfterFrame_ = true;
        return false;
    }
    if (!AnyDirty())
        return true;
    Request(After::Close);
    return false;
}

bool App::AnyDirty()
{
    for (auto& tab : tabs_)
        if (DirtyCount(tab) > 0)
            return true;
    return false;
}

void App::Request(After after, std::filesystem::path path)
{
    after_ = after;
    afterPath_ = std::move(path);
    if (AnyDirty())
    {
        modal_ = "Unsaved changes";
        return;
    }
    Continue();
}

void App::Continue()
{
    const auto after = after_;
    after_ = After::None;
    switch (after)
    {
    case After::None:
        break;
    case After::Close:
        allowClose_ = true;
        PostMessageW(window_, WM_CLOSE, 0, 0);
        break;
    case After::Pick:
        PickAndOpen();
        break;
    case After::OpenText:
        OpenTextFile(afterPath_);
        break;
    case After::OpenBinary:
        OpenBinary(afterPath_);
        break;
    case After::OpenBinaries:
        OpenFolderBinaries(afterPath_);
        break;
    case After::Open:
        OpenFolder(afterPath_);
        break;
    case After::Reload:
    {
        // The same tabs again, each from the file it came from: a packed file or a txt.
        std::vector<std::filesystem::path> files;
        for (const auto& tab : tabs_)
            files.push_back(tab.binary.empty() ? tab.source->TextFile() : tab.binary);
        if (files.empty())
            OpenFolder(std::filesystem::path(folder_));
        else if (binary_)
            for (const auto& file : files)
                OpenBinary(file);
        else if (OpenFolder(std::filesystem::path(folder_), files.front()))
            for (std::size_t i = 1; i < files.size(); ++i)
                OpenTextFile(files[i]);
        break;
    }
    case After::CloseFiles:
        CloseFiles();
        break;
    case After::Profile:
        SwitchProfile(pendingProfile_);
        break;
    case After::PackCountries:
        PackCountries();
        break;
    case After::Import:
        ImportLocales(afterPath_);
        break;
    case After::New:
        ShowNewWorkspace();
        break;
    case After::Pack:
    case After::ExportSql:
    case After::PackDatabase:
        RunFolder(after);
        break;
    }
}

void App::RequestProfile(const app::ProfileListing& listing)
{
    // Once saved, "schema" lives in this folder's eterproto.json, so check what it will resolve to from here.
    auto search = search_;
    search.baseDir = folder_;
    const auto ref = app::ProfileReference(listing.id, search, folder_);
    app::LoadedProfile candidate;
    const auto schema = app::LoadProfileSchema(ref, search, &candidate);
    std::string problems;
    std::size_t found = 0;
    std::error_code ec;
    for (const auto& proto : schema.Protos())
    {
        if (!std::filesystem::exists(folder_ / app::PathFromUtf8(proto.txtFile), ec))
            continue;
        ++found;
        if (const auto mismatch = app::TextHeaderMismatch(proto, folder_))
            problems += *mismatch + "\n";
    }
    if (found == 0)
    {
        ShowError("Profile " + candidate.id.name + " has none of its txt files in this folder, so nothing was changed.");
        return;
    }
    // Headers that don't fit mean the files need converting first; unsaved edits are dealt with before either.
    pendingProfile_ = ref;
    pendingConvert_ = !problems.empty();
    Request(After::Profile);
}

void App::PrepareConversion(const std::string& ref)
{
    auto search = search_;
    search.baseDir = folder_;
    app::LoadedProfile target;
    auto schema = std::make_unique<Schema>(app::LoadProfileSchema(ref, search, &target));
    Conversion conversion{ ref, nullptr, {} };
    std::string changes;
    std::size_t shown = 0;
    for (const auto& tab : tabs_)
    {
        const auto* const to = schema->FindProto(tab.proto->name);
        if (!to)
            continue;
        // From the files on disk: unsaved edits were saved or discarded before this.
        Context loadCtx(true);
        app::Report report;
        const auto rows = app::LoadText(*tab.proto, app::Paths{ folder_, tab.proto }, loadCtx, report);
        Context ctx(true);
        std::vector<std::string> notes;
        auto converted = app::MigrateRows(*tab.proto, *to, rows, ctx, target.id.name, &notes);
        // One line per column and token, with how many rows have it.
        std::vector<std::pair<std::string, std::size_t>> grouped;
        for (const auto& issue : ctx.Issues())
        {
            auto line = PathToUtf8(tab.source->TextFile().filename()) + " " + issue.column + (issue.column.empty() ? "" : ": ") + (issue.token.empty() ? "" : "\"" + issue.token + "\" ")
                + issue.message + (issue.warning ? "" : ", kept as a number");
            const auto it = std::find_if(grouped.begin(), grouped.end(), [&](const auto& entry) { return entry.first == line; });
            if (it != grouped.end())
                ++it->second;
            else
                grouped.emplace_back(std::move(line), issue.row ? 1 : 0);
        }
        for (const auto& [line, count] : grouped)
            if (shown++ < 12)
                changes += line + (count > 1 ? " (" + std::to_string(count) + " rows)" : "") + "\n";
        for (const auto& note : notes)
            if (shown++ < 12)
                changes += PathToUtf8(tab.source->TextFile().filename()) + ": " + note + "\n";
        conversion.files.emplace_back(to, std::move(converted));
    }
    if (shown > 12)
        changes += "...\n";
    conversion.schema = std::move(schema);
    modalText_ = "The txt files here use other columns than profile " + target.id.name + ". Convert them? Columns are matched by field "
        "and tokens by name; each file keeps a .bak copy.\n\n" + (changes.empty() ? std::string("Nothing is lost.\n") : changes);
    conversion_ = std::move(conversion);
    modal_ = "Convert txt files";
}

void App::Convert()
{
    auto conversion = std::move(*conversion_);
    conversion_.reset();
    // What to put back if anything fails: (file, its backup or empty when the file is new).
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> written;
    const auto config = folder_ / L"eterproto.json";
    const auto configBefore = ReadFile(config);
    const auto restore = [&] {
        std::error_code ec;
        for (const auto& [file, backup] : written)
        {
            if (backup.empty())
                std::filesystem::remove(file, ec);
            else
                std::filesystem::copy_file(backup, file, std::filesystem::copy_options::overwrite_existing, ec);
        }
        if (configBefore)
            WriteFile(config, *configBefore);
        else
            std::filesystem::remove(config, ec);
    };
    try
    {
        for (auto& [to, rows] : conversion.files)
        {
            const app::Paths paths{ folder_, to };
            for (const auto& file : { paths.Text(), paths.Names() })
            {
                std::error_code ec;
                if (!std::filesystem::exists(file, ec))
                {
                    written.emplace_back(file, std::filesystem::path{});
                    continue;
                }
                const auto backup = app::BackupPath(file);
                std::filesystem::copy_file(file, backup, ec);
                if (ec)
                    throw std::runtime_error("cannot back up " + PathToUtf8(file) + ": " + ec.message());
                written.emplace_back(file, backup);
            }
            app::Report report;
            app::SaveText(*to, rows, paths, report);
        }
        app::SetWorkspaceSchema(config, conversion.ref);
    }
    catch (const std::exception& error)
    {
        restore();
        ShowError(std::string("Converting failed, nothing was changed: ") + error.what());
        return;
    }
    if (!OpenFolder(std::filesystem::path(folder_)))
    {
        restore();
        return;
    }
    saveMessage_ = "converted to " + profile_.id.name + " (.bak copies kept)";
}

void App::SwitchProfile(const std::string& ref)
{
    if (pendingConvert_)
    {
        pendingConvert_ = false;
        PrepareConversion(ref);
        return;
    }
    const auto file = folder_ / L"eterproto.json";
    const auto before = ReadFile(file);
    try
    {
        app::SetWorkspaceSchema(file, ref);
    }
    catch (const std::exception& error)
    {
        ShowError(std::string("Cannot switch the profile: ") + error.what());
        return;
    }
    if (OpenFolder(std::filesystem::path(folder_)))
        return;
    // OpenFolder kept the session that was open and showed why; put the old file back to match it.
    if (before)
        WriteFile(file, *before);
    else
    {
        std::error_code ignored;
        std::filesystem::remove(file, ignored);
    }
}

void App::RequestSave(std::vector<std::size_t> tabs, bool normalized)
{
    saveQueue_.clear();
    for (const auto index : tabs)
        if (normalized || DirtyCount(tabs_[index]) > 0 || tabs_[index].source->PendingWrite())
            saveQueue_.push_back(index);
    saveOptions_ = {};
    saveOptions_.normalized = normalized;
    // Problems this session introduced (values that don't fit the server field) get one confirmation.
    std::size_t count = 0;
    std::string list;
    for (const auto index : saveQueue_)
    {
        auto& tab = tabs_[index];
        UpdateIssues(tab);
        for (const auto& issue : tab.issues)
        {
            if (!issue.live || issue.warning)
                continue;
            if (++count <= 10)
                list += tab.proto->name + " " + (tab.proto->key != kNoColumn ? tab.Table().FormatCell(issue.row, tab.proto->key) : std::string()) + " " + issue.columnName + ": "
                    + issue.message + "\n";
        }
    }
    if (count > 0)
    {
        modalText_ = std::to_string(count) + (count == 1 ? " edited cell has a problem" : " edited cells have problems") + ":\n\n" + list + (count > 10 ? "...\n" : "")
            + "\nThe server may read these values differently. Save anyway?";
        modal_ = "Save anyway?";
        return;
    }
    RunSaves();
}

void App::RunSaves()
{
    std::string message;
    while (!saveQueue_.empty())
    {
        auto& tab = tabs_[saveQueue_.front()];
        try
        {
            const auto result = tab.source->Save(saveOptions_);
            for (std::size_t i = 0; i < result.written.size(); ++i)
            {
                message += (message.empty() ? "saved " : ", ") + PathToUtf8(result.written[i].filename());
                if (i < result.backups.size())
                    message += " (backup " + PathToUtf8(result.backups[i].filename()) + ")";
            }
            if (result.written.empty())
                message += (message.empty() ? "" : ", ") + PathToUtf8(tab.source->TextFile().filename()) + " unchanged";
        }
        catch (const app::ChangedOnDiskError& error)
        {
            saveMessage_ = message;
            modalText_ = std::string(error.what()) + ".\n\nOverwrite it with this session's version? (A .bak copy of the file on disk is kept.)";
            modal_ = "Changed on disk";
            return;
        }
        catch (const std::exception& error)
        {
            saveQueue_.clear();
            after_ = After::None;
            ShowError("Saving " + PathToUtf8(tab.source->TextFile().filename()) + " failed:\n" + error.what());
            return;
        }
        saveQueue_.erase(saveQueue_.begin());
    }
    saveOptions_.force = false;
    saveMessage_ = message;
    if (after_ != After::None && !AnyDirty())
        Continue();
}

std::string App::Display(const ProtoTab& tab, std::size_t row, std::size_t column) const
{
    const auto& table = tab.Table();
    if (column >= tab.proto->columns.size())
    {
        if (!IsFallback(tab, row, column))
            return app::DecodeToUtf8(table.At(row)[column].text, CodepageOf(tab, column));
        const auto [text, from] = tab.source->Fallback(row, column - tab.proto->columns.size());
        return app::DecodeToUtf8(text, from == app::NameFrom::Korean ? codepages_.text : codepages_.locale);
    }
    const auto& c = tab.proto->columns[column];
    // A root name that is the Korean NAME (no line in the names file) reads as Korean, not as LOCALE_NAME's code page.
    if (column == tab.proto->locale && IsFallback(tab, row, column))
        return app::DecodeToUtf8(tab.source->Fallback(row, 0).first, codepages_.text);
    if (c.kind == Kind::Text || c.kind == Kind::LocaleName)
        return app::DecodeToUtf8(table.At(row)[column].text, codepages_.For(c.kind));
    return table.FormatCell(row, column);
}

const Column& App::ColumnOf(const ProtoTab& tab, std::size_t column) const
{
    const auto& proto = *tab.proto;
    return proto.columns[column < proto.columns.size() ? column : proto.locale];
}

std::string App::ColumnName(const ProtoTab& tab, std::size_t column) const
{
    const auto& proto = *tab.proto;
    // The Korean name is NAME on both protos in the grid (the item txt calls it ITEM_NAME(K); NAME works in conditions).
    if (column == proto.localeFallback && column < proto.columns.size() && proto.columns[column].field == "name")
        return "NAME";
    // In country mode the root LOCALE_NAME says so: the country columns are LOCALE_NAME too.
    if (column == proto.locale && !tab.source->Countries().empty())
        return proto.columns[column].Name() + " (root)";
    if (column < proto.columns.size())
        return proto.columns[column].Name();
    return proto.columns[proto.locale].Name() + " " + tab.source->Countries()[column - proto.columns.size()];
}

bool App::IsFallback(const ProtoTab& tab, std::size_t row, std::size_t column) const
{
    if (column >= tab.proto->columns.size())
        return tab.Table().At(row)[column].extra == 0;
    // The root names: a vnum without a line there gets the Korean NAME (what a pack writes); it is no name of its own.
    return column == tab.proto->locale && tab.proto->localeFallback != kNoColumn && tab.source->Fallback(row, 0).second == app::NameFrom::Korean;
}

unsigned App::CodepageOf(const ProtoTab& tab, std::size_t column) const
{
    if (column >= tab.proto->columns.size())
        return app::CountryCodepage(tab.source->Countries()[column - tab.proto->columns.size()], codepages_.locale);
    return codepages_.For(tab.proto->columns[column].kind);
}

std::optional<std::string> App::EncodeCell(const ProtoTab& tab, std::size_t column, std::string_view utf8) const
{
    if (column >= tab.proto->columns.size())
        return app::EncodeFromUtf8(utf8, CodepageOf(tab, column), IsRomanian(tab.source->Countries()[column - tab.proto->columns.size()]));
    return codepages_.Encode(utf8, tab.proto->columns[column].kind);
}

std::vector<std::size_t> App::ShownColumns(const ProtoTab& tab) const
{
    auto columns = DisplayColumns(*tab.proto);
    const auto& proto = *tab.proto;
    const auto count = tab.source->Countries().size();
    if (count == 0)
        return columns;
    if (allCountries_)
    {
        // Every country right after the root names, where LOCALE_NAME is.
        auto at = std::find(columns.begin(), columns.end(), proto.locale);
        at = at == columns.end() ? columns.end() : at + 1;
        std::vector<std::size_t> countries;
        for (std::size_t i = 0; i < count; ++i)
            countries.push_back(tab.source->CountryColumn(i));
        at = columns.insert(at, countries.begin(), countries.end());
        // Without a root names file the root column would only repeat NAME: the countries take its place.
        if (!tab.source->HasRootNames())
            columns.erase(std::remove(columns.begin(), columns.end(), proto.locale), columns.end());
        return columns;
    }
    if (picked_ >= 0 && static_cast<std::size_t>(picked_) < count)
        std::replace(columns.begin(), columns.end(), tab.proto->locale, tab.source->CountryColumn(static_cast<std::size_t>(picked_)));
    return columns;
}

void App::ApplyColumns()
{
    for (auto& tab : tabs_)
    {
        tab.columns = ShownColumns(tab);
        tab.groups.clear();
        tab.sort.clear();
        tab.filterDirty = true;
    }
}

void App::PickCountry(int index)
{
    if (index < 0 && !countries_.empty() && !HasRootNames())
        return;   // no root names file: (root) holds nothing
    picked_ = index >= 0 && static_cast<std::size_t>(index) < countries_.size() ? index : -1;
    settings_.recentCountries[PathToUtf8(folder_)] = picked_ < 0 ? std::string() : countries_[static_cast<std::size_t>(picked_)];
    settings_.Save();
    ApplyColumns();
}

void App::UseKoreanNames(bool korean)
{
    settings_.koreanNames = korean;
    settings_.Save();
    codepages_.text = korean ? 949u : codepages_.locale;
    for (auto& tab : tabs_)
        tab.filterDirty = true;
}

void App::ShowAllCountries(bool all)
{
    allCountries_ = all;
    ApplyColumns();
}

namespace {

ProtoTab MakeTab(const Proto& proto, app::TextSource source)
{
    ProtoTab tab;
    tab.proto = &proto;
    tab.source = std::make_unique<app::TextSource>(std::move(source));
    tab.columns = DisplayColumns(proto);
    // Quick filters for the rank and type enums, whatever the profile calls their columns.
    for (const auto* const field : { "rank", "type" })
        for (std::size_t column = 0; column < proto.columns.size(); ++column)
            if (proto.columns[column].field == field && proto.columns[column].kind == Kind::Enum && proto.columns[column].InText())
                tab.enumFilters.emplace_back(column, -1);
    return tab;
}

// A proto's txt in dir: its own file (with the country columns), or a file named otherwise with the names file next to it.
app::TextSource SourceFor(const Proto& proto, const std::filesystem::path& dir, const std::filesystem::path& file, const std::vector<std::string>& countries)
{
    if (!file.empty() && file.filename() != app::PathFromUtf8(proto.txtFile))
        return app::TextSource::Open(proto, dir, app::NamesLayout{ app::NamesFileFor(file, proto), {}, file });
    return countries.empty() || proto.locale == kNoColumn ? app::TextSource::Open(proto, dir) : app::TextSource::OpenCountries(proto, dir, countries);
}

std::vector<std::filesystem::path> g_drops;

}

void QueueDrop(std::filesystem::path path)
{
    g_drops.push_back(std::move(path));
}

bool App::OpenFolder(const std::filesystem::path& dir, const std::filesystem::path& file)
{
    try
    {
        // The same layered eterproto.json files and profile lookup as eterproto-cli run in this folder.
        const auto workspace = app::ResolveWorkspace(dir, dir, std::nullopt, std::nullopt);
        app::LoadedProfile profile;
        auto schema = std::make_unique<Schema>(app::LoadProfileSchema(workspace.ref, workspace.search, &profile));
        app::ApplyCountryNames(*schema, workspace.config);
        std::error_code ignored;
        std::vector<const Proto*> protos;
        for (const auto& proto : schema->Protos())
            protos.push_back(&proto);
        // Country mode: a shared txt and country folders with names (or "countries" in eterproto.json).
        std::vector<std::string> missingCountries;
        const auto countries = app::GuiCountries(workspace.config, dir, protos, &missingCountries);
        std::vector<ProtoTab> tabs;
        if (!file.empty())
        {
            const auto* const proto = app::ProtoOfText(*schema, file, app::IdentifyProtoFile(file).proto);
            if (!proto)
                throw std::runtime_error(PathToUtf8(file.filename()) + " is not a txt of profile " + profile.id.name + " (its header is not one of the profile's)");
            tabs.push_back(MakeTab(*proto, SourceFor(*proto, dir, file, countries)));
        }
        for (const auto& proto : schema->Protos())
        {
            if (!file.empty() || !std::filesystem::exists(dir / app::PathFromUtf8(proto.txtFile), ignored))
                continue;
            tabs.push_back(MakeTab(proto, SourceFor(proto, dir, {}, countries)));
        }
        if (tabs.empty() && file.empty())
        {
            // No txt: the packed files of a client instead. Here: open them; in country folders (a client's locale
            // folder, or a pack folder with one): offer to unpack them or to open one country.
            std::vector<const Proto*> packed;
            for (const auto* const proto : protos)
                if (proto->binary)
                    packed.push_back(proto);
            if (OpenFolderBinaries(dir))
            {
                saveMessage_ += " (no txt in this folder: its packed files; File > Unpack client locales... turns a client into txt)";
                return true;
            }
            const auto root = app::ClientLocaleRoot(dir, packed);
            auto found = app::DetectCountries(root, packed, app::CountryFiles::Binary);
            if (!found.empty())
            {
                clientLocale_ = ClientLocale{ root, std::move(found), 0 };
                const auto base = std::find(clientLocale_->countries.begin(), clientLocale_->countries.end(), countriesBase_);
                if (base != clientLocale_->countries.end())
                    clientLocale_->pick = static_cast<int>(base - clientLocale_->countries.begin());
                modal_ = "Client locale folder";
                return false;
            }
        }
        if (tabs.empty())
            throw std::runtime_error("no proto txt files of profile " + profile.id.name + " in " + PathToUtf8(dir)
                + " (nor packed item_proto / mob_proto, nor country folders with them)");

        massUpdate_.Reset();
        ResetEditPanel();
        ResetGridEdit();
        schema_ = std::move(schema);
        tabs_ = std::move(tabs);
        active_ = 0;
        folder_ = dir;
        binary_ = false;
        sql_ = workspace.config.sql;
        profile_ = std::move(profile);
        search_ = workspace.search;
        profiles_ = app::ListProfiles(search_);
        codepages_ = app::Codepages{ settings_.koreanNames ? 949u : workspace.config.codepage, workspace.config.codepage, workspace.config.foldRomanian };
        countries_ = countries;
        countriesBase_ = workspace.config.CountriesBase();
        allCountries_ = false;
        picked_ = -1;
        if (const auto remembered = settings_.recentCountries.find(PathToUtf8(dir)); remembered != settings_.recentCountries.end())
        {
            if (const auto found = std::find(countries_.begin(), countries_.end(), remembered->second); found != countries_.end())
                picked_ = static_cast<int>(found - countries_.begin());
        }
        else
        {
            // First time here: the default language when it has a folder (else the root names, which are in it).
            for (std::size_t i = 0; i < countries_.size(); ++i)
                if (IsBaseCountry(countries_[i]))
                    picked_ = static_cast<int>(i);
        }
        // No root names file: (root) would only repeat NAME, so a country is shown (the default one, else the first).
        if (picked_ < 0 && !countries_.empty() && !HasRootNames())
        {
            picked_ = 0;
            for (std::size_t i = 0; i < countries_.size(); ++i)
                if (IsBaseCountry(countries_[i]))
                    picked_ = static_cast<int>(i);
        }
        ApplyColumns();
        for (auto& tab : tabs_)
        {
            CompileFilter(tab);
            RefreshView(tab);
        }
        if (!missingCountries.empty())
        {
            std::string list;
            for (const auto& country : missingCountries)
                list += (list.empty() ? "" : ", ") + country;
            saveMessage_ = "warning: \"countries\" in eterproto.json lists " + list + (missingCountries.size() == 1 ? ", which has" : ", which have") + " no folder here";
        }
        else if (workspace.detected)
            saveMessage_ = "opened with profile " + profile_.id.name + ": the txt headers are its (no eterproto.json names a profile)";
        settings_.AddRecent(PathToUtf8(file.empty() ? dir : file), profile_.id.name);
        settings_.Save();
        UpdateTitle();
        return true;
    }
    catch (const std::exception& error)
    {
        ShowError("Cannot open " + PathToUtf8(dir) + ":\n" + error.what());
        return false;
    }
}

ProtoTab* App::TabOf(const std::string& proto)
{
    for (auto& tab : tabs_)
        if (tab.proto->name == proto)
            return &tab;
    return nullptr;
}

void App::ShowTab(ProtoTab& tab)
{
    selectTab_ = static_cast<std::size_t>(&tab - tabs_.data());
    CompileFilter(tab);
    RefreshView(tab);
    ApplyColumns();
}

void App::PutTab(ProtoTab tab)
{
    for (auto& open : tabs_)
        if (open.proto->name == tab.proto->name)
        {
            massUpdate_.Reset();
            ResetEditPanel();
            ResetGridEdit();
            open = std::move(tab);
            ShowTab(open);
            return;
        }
    tabs_.push_back(std::move(tab));
    ShowTab(tabs_.back());
}

namespace {

std::runtime_error NotProfileText(const std::filesystem::path& path, const std::string& profile)
{
    return std::runtime_error(PathToUtf8(path.filename()) + " is not a txt of profile " + profile + " (its header is not one of the profile's)");
}

}

void App::OpenPath(const std::filesystem::path& path)
{
    const auto info = app::IdentifyProtoFile(path);
    const auto dir = path.parent_path();
    std::error_code ec;
    const auto sameFolder = !folder_.empty() && std::filesystem::equivalent(dir, folder_, ec);
    switch (info.kind)
    {
    case app::ProtoFileKind::Folder:
        Request(After::Open, path);
        return;
    case app::ProtoFileKind::Text:
        // A txt of the open folder joins it as a tab, or replaces its proto's tab once unsaved edits are dealt with;
        // anything else opens that file by itself.
        if (sameFolder && !binary_ && schema_)
        {
            const auto* const proto = app::ProtoOfText(*schema_, path, info.proto);
            if (!proto)
                throw NotProfileText(path, profile_.id.name);
            if (const auto* const tab = TabOf(proto->name))
            {
                if (std::filesystem::equivalent(tab->source->TextFile(), path, ec))
                    selectTab_ = static_cast<std::size_t>(tab - tabs_.data());
                else
                    Request(After::OpenText, path);
                return;
            }
            PutTab(MakeTab(*proto, SourceFor(*proto, folder_, path, countries_)));
            saveMessage_ = "opened " + PathToUtf8(path.filename());
            return;
        }
        Request(After::OpenText, path);
        return;
    case app::ProtoFileKind::Binary:
        // The other proto of the open binaries joins them without asking.
        if (binary_ && sameFolder && !TabOf(info.proto))
            OpenBinary(path);
        else
            Request(After::OpenBinary, path);
        return;
    case app::ProtoFileKind::Names:
        ApplyNames(path, info.proto);
        return;
    default:
        ShowError(PathToUtf8(path) + " is not a proto file (item_proto / mob_proto, their .txt or a names file).");
    }
}

void App::OpenTextFile(const std::filesystem::path& path)
{
    std::error_code ec;
    const auto dir = path.parent_path();
    // A txt of the open folder replaces its proto's tab; anything else opens just that file, with its names file.
    if (!binary_ && schema_ && !folder_.empty() && std::filesystem::equivalent(dir, folder_, ec))
    {
        const auto* const proto = app::ProtoOfText(*schema_, path, app::IdentifyProtoFile(path).proto);
        if (!proto)
            throw NotProfileText(path, profile_.id.name);
        PutTab(MakeTab(*proto, SourceFor(*proto, folder_, path, countries_)));
    }
    else if (!OpenFolder(dir, path))
        return;
    saveMessage_ = "opened " + PathToUtf8(path.filename());
}

void App::OpenBinary(const std::filesystem::path& path)
{
    const auto info = app::IdentifyProtoFile(path);
    const auto dir = path.parent_path();
    const auto workspace = app::ResolveWorkspace(dir, dir, std::nullopt, std::nullopt);
    std::error_code ec;
    const auto sameFolder = binary_ && std::filesystem::equivalent(dir, folder_, ec);
    // The folder's profile when it reads the file; with a binary of the same folder already open, that one's.
    const auto preferred = sameFolder ? (profile_.id.builtin ? "builtin:" + profile_.id.name : PathToUtf8(profile_.id.file)) : workspace.ref;
    const auto pick = app::PickBinaryProfile(path, info.proto, preferred, workspace.search);
    if (!pick)
        throw std::runtime_error("no profile reads " + PathToUtf8(path) + " (its record size is not one of theirs)");
    app::LoadedProfile profile;
    auto schema = std::make_unique<Schema>(app::LoadProfileSchema(pick->ref, workspace.search, &profile));
    const auto& proto = schema->GetProto(info.proto);
    Context ctx(true);
    auto rows = app::LoadBinFile(proto, path, ctx);
    const auto names = proto.locale != kNoColumn ? " and " + proto.namesFile : std::string();
    auto message = "opened " + PathToUtf8(path.filename()) + " with profile " + profile.id.name + " (record size " + std::to_string(pick->stride)
        + "); Save writes " + proto.txtFile + names + " in its folder";
    if (!pick->note.empty())
        message += " (eterproto.json there: " + pick->note + ")";

    // Another binary of the same folder: a tab next to the others, with its own profile when it needs another one.
    // One of a proto already open replaces that tab, since both would save to the same txt.
    if (sameFolder)
    {
        std::shared_ptr<const Schema> own;
        const Proto* tabProto = schema_->FindProto(info.proto);
        if (profile.id.name != profile_.id.name || !tabProto)
        {
            tabProto = &proto;
            own = std::move(schema);
        }
        auto tab = MakeTab(*tabProto, app::TextSource::FromBinary(*tabProto, dir, rows));
        tab.schema = std::move(own);
        tab.binary = path;
        if (const auto* const open = TabOf(info.proto))
            message += "; it replaces the tab of " + PathToUtf8((open->binary.empty() ? open->source->TextFile() : open->binary).filename());
        PutTab(std::move(tab));
        saveMessage_ = message;
        return;
    }
    std::vector<ProtoTab> tabs;
    tabs.push_back(MakeTab(proto, app::TextSource::FromBinary(proto, dir, rows)));
    tabs.back().binary = path;
    massUpdate_.Reset();
    ResetEditPanel();
    ResetGridEdit();
    schema_ = std::move(schema);
    tabs_ = std::move(tabs);
    active_ = 0;
    folder_ = dir;
    binary_ = true;
    sql_.reset();
    profile_ = std::move(profile);
    search_ = workspace.search;
    profiles_ = app::ListProfiles(search_);
    codepages_ = app::Codepages{ settings_.koreanNames ? 949u : workspace.config.codepage, workspace.config.codepage, workspace.config.foldRomanian };
    countries_.clear();
    allCountries_ = false;
    picked_ = -1;
    ApplyColumns();
    for (auto& tab : tabs_)
    {
        CompileFilter(tab);
        RefreshView(tab);
    }
    saveMessage_ = message;
    settings_.AddRecent(PathToUtf8(path), profile_.id.name);
    settings_.Save();
    UpdateTitle();
}

void App::ApplyNames(const std::filesystem::path& path, const std::string& proto)
{
    // A names file whose name doesn't say item or mob goes to the tab shown.
    auto* const tab = proto.empty() ? ActiveTab() : TabOf(proto);
    if (!tab)
    {
        ShowError("Open " + (proto.empty() ? std::string("item_proto or mob_proto") : proto + "_proto") + " first (its .txt or the packed file), then drop "
            + PathToUtf8(path.filename()) + " on it.");
        return;
    }
    // A names file inside one of the workspace's country folders fills that country; anything else the root names.
    std::optional<std::size_t> country;
    std::string code = PathToUtf8(path.parent_path().filename());
    for (auto& c : code)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const auto& countries = tab->source->Countries();
    if (const auto found = std::find(countries.begin(), countries.end(), code); found != countries.end())
        country = static_cast<std::size_t>(found - countries.begin());
    const auto count = tab->source->ReplaceNames(path, country);
    selectTab_ = static_cast<std::size_t>(tab - tabs_.data());
    saveMessage_ = std::to_string(count) + " names from " + PathToUtf8(path.filename())
        + (country ? " into " + code + "; Save writes them into " + code + "/" + tab->proto->CountryNames() + " of this folder"
                   : "; Save writes them to the names file of " + PathToUtf8(tab->source->TextFile().filename()));
}

void App::DrainDrops()
{
    // While the unsaved-changes prompt is up the drops wait for it: names dropped with a proto go to the new tab.
    if (g_drops.empty() || after_ != After::None)
        return;
    // Proto files first, so a txt and its names file dropped together open in the right order.
    auto drops = std::move(g_drops);
    g_drops.clear();
    std::stable_partition(drops.begin(), drops.end(), [](const std::filesystem::path& path) { return app::IdentifyProtoFile(path).kind != app::ProtoFileKind::Names; });
    for (std::size_t i = 0; i < drops.size(); ++i)
    {
        if (after_ != After::None)
        {
            g_drops.insert(g_drops.begin(), drops.begin() + static_cast<std::ptrdiff_t>(i), drops.end());
            return;
        }
        Guard([&] { OpenPath(drops[i]); });
    }
}

void App::CompileFilter(ProtoTab& tab)
{
    tab.filterDirty = false;
    const auto& proto = *tab.proto;
    app::FilterBar bar;
    bar.search = tab.search;
    // With a country column shown, a text search also looks at the country's names: RefreshView matches it there.
    tab.countrySearch.clear();
    const std::string_view search = tab.search;
    const auto textSearch = std::any_of(search.begin(), search.end(), [](char c) { return !std::isdigit(static_cast<unsigned char>(c)) && c != '-' && c != ' '; });
    if (textSearch && std::any_of(tab.columns.begin(), tab.columns.end(), [&](std::size_t column) { return column >= proto.columns.size(); }))
    {
        for (const auto c : search)
            tab.countrySearch += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        bar.search.clear();
    }
    const auto number = [](const char* text) -> std::optional<std::int64_t> { return ParseInteger(text); };
    bar.vnumFrom = number(tab.vnumFrom);
    bar.vnumTo = number(tab.vnumTo);
    bar.levelFrom = number(tab.levelFrom);
    bar.levelTo = number(tab.levelTo);
    for (const auto& [column, index] : tab.enumFilters)
        if (index >= 0)
            bar.enums.emplace_back(column, static_cast<std::int64_t>(index) + proto.columns[column].style.base);
    // The Where line is checked alone first, so an error points into what the user typed.
    try
    {
        app::Filter(tab.where, tab.Table(), codepages_);
    }
    catch (const app::StatementError& error)
    {
        tab.filterError = "column " + std::to_string(error.Position()) + ": " + error.what();
        return;
    }
    bar.where = tab.where;
    try
    {
        const auto condition = app::FilterCondition(proto, bar);
        tab.filter.emplace(condition, tab.Table(), codepages_);
        tab.condition = condition;
        tab.filterError.clear();
    }
    catch (const app::StatementError& error)
    {
        tab.filterError = error.what();
        return;
    }
    tab.viewVersion = kNever;
}

void App::RefreshView(ProtoTab& tab)
{
    auto& table = tab.Table();
    tab.viewVersion = table.Version();
    tab.selected.resize(table.Size(), 0);
    tab.view.clear();
    try
    {
        for (std::size_t row = 0; row < table.Size(); ++row)
        {
            if (table.Deleted(row) || (tab.filter && !tab.filter->Match(table, row)))
                continue;
            if (tab.missingOnly && std::none_of(tab.columns.begin(), tab.columns.end(), [&](std::size_t column) { return IsFallback(tab, row, column); }))
                continue;
            if (!tab.countrySearch.empty())
            {
                const auto& proto = *tab.proto;
                const auto contains = [&](std::size_t column) {
                    auto text = Display(tab, row, column);
                    for (auto& c : text)
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    return text.find(tab.countrySearch) != std::string::npos;
                };
                const auto found = (proto.localeFallback != kNoColumn && contains(proto.localeFallback)) || contains(proto.locale)
                    || std::any_of(tab.columns.begin(), tab.columns.end(), [&](std::size_t column) { return column >= proto.columns.size() && contains(column); });
                if (!found)
                    continue;
            }
            if (tab.changedOnly && !table.Added(row))
            {
                auto changed = false;
                for (std::size_t column = 0; column < table.ColumnCount() && !changed; ++column)
                    changed = table.Dirty(row, column);
                if (!changed)
                    continue;
            }
            tab.view.push_back(row);
        }
    }
    catch (const app::StatementError& error)
    {
        tab.filterError = error.what();
        tab.view.clear();
    }
    SortView(*this, tab);
    // The draft row stays last, whatever the sort and the filter, until it is added.
    if (tab.draft != kNoColumn)
    {
        if (tab.draft >= table.Size() || table.Deleted(tab.draft) || !table.Added(tab.draft))
            tab.draft = kNoColumn;
        else
        {
            tab.view.erase(std::remove(tab.view.begin(), tab.view.end(), tab.draft), tab.view.end());
            tab.view.push_back(tab.draft);
        }
    }
}

std::size_t App::DirtyCount(ProtoTab& tab)
{
    if (tab.dirtyVersion != tab.Table().Version())
    {
        tab.dirtyCount = tab.Table().DirtyCount();
        tab.dirtyVersion = tab.Table().Version();
    }
    return tab.dirtyCount;
}

void App::JumpTo(ProtoTab& tab, std::size_t row)
{
    if (row >= tab.Table().Size())
        return;
    if (std::find(tab.view.begin(), tab.view.end(), row) == tab.view.end())
    {
        // The row is filtered out: clear the filter so the jump lands somewhere visible.
        tab.search[0] = tab.where[0] = tab.vnumFrom[0] = tab.vnumTo[0] = tab.levelFrom[0] = tab.levelTo[0] = 0;
        for (auto& filter : tab.enumFilters)
            filter.second = -1;
        tab.changedOnly = false;
        CompileFilter(tab);
        RefreshView(tab);
    }
    std::fill(tab.selected.begin(), tab.selected.end(), 0);
    tab.selected[row] = 1;
    tab.current = row;
    tab.anchor = row;
    tab.scrollToCurrent = true;
}

void App::UpdateIssues(ProtoTab& tab)
{
    auto& table = tab.Table();
    if (tab.issuesVersion == table.Version())
        return;
    tab.issuesVersion = table.Version();
    tab.issues.clear();
    tab.cellIssues.clear();
    const auto& proto = *tab.proto;
    const auto columnOf = [&proto](const std::string& name) {
        for (std::size_t i = 0; i < proto.columns.size(); ++i)
            if (proto.columns[i].Name() == name)
                return i;
        return kNoColumn;
    };
    for (const auto& issue : tab.source->Issues())
    {
        IssueLine line;
        line.row = tab.source->IssueRow(issue);
        line.column = columnOf(issue.column);
        line.fileLine = tab.source->IssueLine(issue);
        line.columnName = issue.column;
        line.message = issue.message + (issue.token.empty() ? std::string() : " \"" + issue.token + "\"");
        line.warning = issue.warning;
        // An issue on a cell the user has since edited no longer describes it.
        if (line.row != kNoColumn && (line.row >= table.Size() || table.Deleted(line.row) || (line.column != kNoColumn && table.Dirty(line.row, line.column))))
            continue;
        if (line.row != kNoColumn && line.column != kNoColumn && !line.warning)
            tab.cellIssues[{ line.row, line.column }] = line.message;
        tab.issues.push_back(std::move(line));
    }
    for (std::size_t row = 0; row < table.Size(); ++row)
    {
        if (table.Deleted(row))
            continue;
        const auto saved = table.Saved(row);
        for (std::size_t column = 0; column < proto.columns.size(); ++column)
        {
            if (saved && !table.Dirty(row, column))
                continue;
            if (const auto problem = app::RangeIssue(proto, column, table.At(row)[column]))
            {
                IssueLine line;
                line.row = row;
                line.column = column;
                line.columnName = proto.columns[column].Name();
                line.message = *problem;
                line.live = true;
                tab.cellIssues[{ row, column }] = line.message;
                tab.issues.push_back(std::move(line));
            }
        }
    }
}

void App::UpdateTitle()
{
    const std::string version = ETERPROTO_VERSION;
    const auto name = L"EterProto ReMIX GUI " + std::wstring(version.begin(), version.end());
    std::wstring title = name;
    if (!folder_.empty())
    {
        auto dirty = false;
        for (auto& tab : tabs_)
            dirty = dirty || DirtyCount(tab) > 0;
        title = (dirty ? L"* " : L"") + name + L" - " + folder_.wstring() + L"  (profile: " + app::PathFromUtf8(profile_.id.name).wstring() + L")";
    }
    if (title != title_)
    {
        title_ = title;
        SetWindowTextW(window_, title_.c_str());
    }
}

void App::PickAndOpen()
{
    if (const auto folder = PickFolder(window_))
        OpenFolder(*folder);
}

void App::CloseFiles()
{
    const auto closed = PathToUtf8(folder_);
    massUpdate_.Reset();
    ResetEditPanel();
    ResetGridEdit();
    tabs_.clear();   // before the schema their protos point into
    schema_.reset();
    active_ = 0;
    selectTab_.reset();
    folder_.clear();
    binary_ = false;
    sql_.reset();
    profile_ = {};
    search_ = {};
    profiles_.clear();
    pendingProfile_.clear();
    pendingConvert_ = false;
    conversion_.reset();
    codepages_ = {};
    countries_.clear();
    picked_ = -1;
    allCountries_ = false;
    showIssues = false;
    showMassUpdate = false;
    saveMessage_ = "closed " + closed;
    UpdateTitle();
}

void App::DrawMenu()
{
    if (!ImGui::BeginMenuBar())
        return;
    if (ImGui::BeginMenu("File"))
    {
        if (ImGui::MenuItem("New workspace...", "Ctrl+N"))
            Guard([&] { Request(After::New); });
        if (ImGui::MenuItem("Open file..."))
            Guard([&] {
                if (const auto file = PickFile(window_, L"Open item_proto / mob_proto (packed), their .txt or a names file"))
                    OpenPath(*file);
            });
        if (ImGui::MenuItem("Open folder...", "Ctrl+O"))
            Guard([&] { Request(After::Pick); });
        DrawRecentMenu();
        if (ImGui::MenuItem("Unpack client locales..."))
            Guard([&] { Request(After::Import); });
        if (ImGui::MenuItem("Reload", nullptr, false, !folder_.empty()))
            Guard([&] { Request(After::Reload); });
        // At the end of the frame, like Save, so a field still being typed in counts as an unsaved change.
        if (ImGui::MenuItem("Close", nullptr, false, !folder_.empty()))
            closeFilesAfterFrame_ = true;
        ImGui::Separator();
        if (ImGui::MenuItem("Save", "Ctrl+S", false, ActiveTab() != nullptr))
            saveAfterFrame_ = std::vector<std::size_t>{ active_ };
        if (ImGui::MenuItem("Save all", "Ctrl+Shift+S", false, !tabs_.empty()))
            Guard([&] {
                std::vector<std::size_t> all;
                for (std::size_t i = 0; i < tabs_.size(); ++i)
                    all.push_back(i);
                RequestSave(all, false);
            });
        if (ImGui::MenuItem("Save normalized...", nullptr, false, ActiveTab() != nullptr))
        {
            modalText_ = "This rewrites the whole " + PathToUtf8(ActiveTab()->source->TextFile().filename()) + " in the kit's canonical form (CRLF, header from the schema, every row re-spelled), "
                "so a diff will show every line. Comment lines and rows skipped for a bad vnum are dropped. A .bak copy is kept. Continue?";
            modal_ = "Save normalized?";
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Exit"))
            PostMessageW(window_, WM_CLOSE, 0, 0);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit"))
    {
        auto* const tab = ActiveTab();
        if (ImGui::MenuItem("Undo", "Ctrl+Z", false, tab && tab->Table().UndoDepth() > 0))
            tab->Table().Undo();
        if (ImGui::MenuItem("Redo", "Ctrl+Y", false, tab != nullptr))
            tab->Table().Redo();
        ImGui::Separator();
        if (ImGui::MenuItem("New row", "Insert", false, tab != nullptr && tab->proto->key != kNoColumn))
            Guard([&] { NewRow(*tab); });
        if (ImGui::MenuItem("Duplicate rows...", "Ctrl+D", false, tab != nullptr && tab->current != kNoColumn))
            Guard([&] { DuplicateRow(*tab); });
        if (ImGui::MenuItem("Delete rows", "Ctrl+Delete", false, tab != nullptr && tab->current != kNoColumn))
            Guard([&] { DeleteRows(*tab); });
        ImGui::Separator();
        if (ImGui::MenuItem("Find", "Ctrl+F", false, tab != nullptr))
            focusSearch = true;
        ImGui::Separator();
        if (ImGui::MenuItem("Copy rows as txt lines", nullptr, false, tab != nullptr))
            Guard([&] { CopyRows(*tab, app::SnippetFormat::Text); });
        if (ImGui::MenuItem("Copy rows as names lines", nullptr, false, tab != nullptr && tab->proto->locale != kNoColumn))
            Guard([&] { CopyRows(*tab, app::SnippetFormat::Names); });
        if (ImGui::MenuItem("Copy rows as SQL", nullptr, false, tab != nullptr))
            Guard([&] { CopyRows(*tab, app::SnippetFormat::Sql); });
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View"))
    {
        ImGui::MenuItem("Issues", nullptr, &showIssues, !tabs_.empty());
        if (ImGui::MenuItem("Edit panel", "Ctrl+E", EditPanelShown()))
            ShowEditPanel(!EditPanelShown());
        auto all = allCountries_;
        if (ImGui::MenuItem("All countries", nullptr, &all, !countries_.empty()))
            ShowAllCountries(all);
        if (ImGui::BeginMenu("Theme"))
        {
            if (ImGui::MenuItem("Auto (follows Windows)", nullptr, settings_.theme == app::kAutoTheme))
                UseTheme(app::kAutoTheme);
            ImGui::SetItemTooltip("Neon Noir when Windows apps are dark, Porcelain Rose when they are light");
            ImGui::Separator();
            for (const auto& theme : Themes())
                if (ImGui::MenuItem(theme.label, nullptr, settings_.theme == theme.id))
                    UseTheme(theme.id);
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Tools"))
    {
        ImGui::MenuItem("Mass update", "Ctrl+M", &showMassUpdate, !tabs_.empty());
        if (ImGui::MenuItem("Pack all countries", nullptr, false, !countries_.empty()))
            Guard([&] { Request(After::PackCountries); });
        // A folder of txt files: the packed files from the txt, an SQL file, or the packed files from the database.
        const auto plainFolder = PlainFolder();
        if (ImGui::MenuItem("Pack", "Ctrl+P", false, plainFolder))
            Guard([&] { Request(After::Pack); });
        ImGui::SetItemTooltip("Writes the client's item_proto / mob_proto into this folder from its txt files, like eterproto-cli pack all.");
        if (ImGui::MenuItem("Export SQL", nullptr, false, plainFolder))
            Guard([&] { Request(After::ExportSql); });
        ImGui::SetItemTooltip("Writes item_proto.sql / mob_proto.sql (an upsert of every row) into this folder, like eterproto-cli convert all --to sql.");
        if (ImGui::MenuItem("Pack from database", nullptr, false, plainFolder && sql_.has_value()))
            Guard([&] { Request(After::PackDatabase); });
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip(sql_ ? "Writes the client's item_proto / mob_proto into this folder from the database tables, like Mysql2Proto."
                                   : "Needs an \"sql\" section in this folder's eterproto.json (see eterproto.json.sample).");
        ImGui::Separator();
        if (ImGui::MenuItem("Add language...", nullptr, false, !tabs_.empty() && !binary_))
            OpenAddLanguage();
        ImGui::SetItemTooltip("A country folder with empty names files: every name falls back to the root names until it is translated.");
        ImGui::EndMenu();
    }
    // After Tools: the right-aligned profile / code page combos don't move.
    if (ImGui::BeginMenu("Help"))
    {
        if (ImGui::MenuItem("About EterProto ReMIX"))
            modal_ = "About EterProto ReMIX";
        ImGui::EndMenu();
    }
    if (!tabs_.empty())
    {
        // Rounded pills for the combos up here.
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ImGui::GetFrameHeight() * 0.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, Rgb(CurrentTheme().raised));
        DrawProfileAndCodepage();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }
    ImGui::EndMenuBar();
}

void App::UseTheme(std::string_view id)
{
    const auto& theme = app::ResolveTheme(id, SystemPrefersLight());
    if (theme.font != CurrentTheme().font)
        RequestFontReload(theme.font);
    ApplyTheme(theme);
    if (settings_.theme == id)
        return;
    settings_.theme = std::string(id);
    settings_.Save();
}

void App::FollowSystemTheme()
{
    if (settings_.theme == app::kAutoTheme)
        UseTheme(app::kAutoTheme);
}

void App::ShowEditPanel(bool show)
{
    if (settings_.editPanel == show)
        return;
    settings_.editPanel = show;
    settings_.Save();
}

void App::PackCountries()
{
    // The same write settings as eterproto-cli pack in this folder.
    const auto workspace = app::ResolveWorkspace(folder_, folder_, std::nullopt, std::nullopt);
    std::vector<std::string> warnings;
    const auto writes = app::WriteOptionsFor(*schema_, {}, std::nullopt, workspace.config, profile_.id.name, search_, &warnings);
    std::vector<const Proto*> protos;
    for (const auto& tab : tabs_)
        protos.push_back(tab.proto);
    // "countries_out" (a client's <pack>/locale, say) like eterproto-cli pack, else next to the names.
    const auto out = workspace.config.countriesOut.value_or(folder_);
    const auto results = app::MultiPack(protos, countries_, app::CountryRunOptions{ folder_, out, false, writes });

    constexpr std::size_t kShownLines = 30;
    std::vector<std::string> lines;
    for (const auto& warning : warnings)
        lines.push_back("warning: " + warning);
    std::size_t binaries = 0;
    std::size_t backups = 0;
    auto failed = false;
    for (const auto& result : results)
    {
        for (const auto& line : result.report.lines)
            lines.push_back(line);
        binaries += result.report.written.size();
        backups += result.report.backups.size();
        failed = failed || result.exit != 0;
    }
    std::string text = failed ? "Packing stopped; see below.\n\n"
                              : "Packed " + std::to_string(countries_.size()) + " countries into " + PathToUtf8(out) + ": "
            + std::to_string(binaries) + " binaries, " + std::to_string(backups) + " backups.\n\n";
    for (std::size_t i = 0; i < lines.size() && i < kShownLines; ++i)
        text += lines[i] + "\n";
    if (lines.size() > kShownLines)
        text += "... " + std::to_string(lines.size() - kShownLines) + " more lines\n";
    modalText_ = std::move(text);
    modal_ = "Pack all countries";
    saveMessage_ = failed ? "pack all countries failed" : "packed " + std::to_string(countries_.size()) + " countries (" + std::to_string(backups) + " backups)";
}

bool App::OpenFolderBinaries(const std::filesystem::path& dir)
{
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (const auto* const name : { L"item_proto", L"mob_proto" })
        if (std::filesystem::is_regular_file(dir / name, ec))
            files.push_back(dir / name);
    if (files.empty())
        return false;
    // The second joins the first: same folder, both packed.
    for (const auto& file : files)
        OpenBinary(file);
    return true;
}

void App::DrawClientLocale()
{
    if (!ImGui::BeginPopupModal("Client locale folder", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    if (!clientLocale_ || clientLocale_->countries.empty())
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    auto& client = *clientLocale_;
    const auto font = ImGui::GetFontSize();
    const auto flag = FlagSize();
    ImGui::PushTextWrapPos(font * 36);
    ImGui::Text("%s is a client's locale folder: %zu countries with packed item_proto / mob_proto, and no txt to edit.",
        PathToUtf8(client.root).c_str(), client.countries.size());
    ImGui::PopTextWrapPos();
    // The countries, flags in a row.
    {
        auto* const draw = ImGui::GetWindowDrawList();
        auto at = ImGui::GetCursorScreenPos();
        const auto right = at.x + font * 36;
        const auto step = flag.x + ImGui::CalcTextSize("www").x;
        auto x = at.x;
        for (const auto& country : client.countries)
        {
            if (x + step > right)
            {
                x = at.x;
                at.y += ImGui::GetTextLineHeightWithSpacing();
            }
            DrawFlag(draw, { x, at.y + (ImGui::GetTextLineHeight() - flag.y) * 0.5f }, flag, country);
            draw->AddText({ x + flag.x + 3, at.y }, ImGui::GetColorU32(ImGuiCol_TextDisabled), country.c_str());
            x += step;
        }
        ImGui::Dummy({ font * 36, at.y - ImGui::GetCursorScreenPos().y + ImGui::GetTextLineHeightWithSpacing() });
    }
    ImGui::Separator();
    const ImVec2 button(font * 12, 0);
    if (ImGui::Button("Unpack client locales...", button))
    {
        ImGui::CloseCurrentPopup();
        Request(After::Import, client.root);
    }
    ImGui::SameLine();
    ImGui::PushTextWrapPos(font * 37);
    ImGui::TextDisabled("Every country into one shared txt and a names file per country, in a folder you pick: the way to edit them.");
    ImGui::PopTextWrapPos();

    ImGui::Spacing();
    const auto& picked = client.countries[static_cast<std::size_t>(client.pick)];
    // The label leaves room for the flag, drawn over the frame once the combo is drawn.
    const auto space = std::max(1.0f, ImGui::CalcTextSize(" ").x);
    const auto label = std::string(static_cast<std::size_t>(std::ceil((flag.x + 8) / space)), ' ') + picked;
    const auto comboAt = ImGui::GetCursorScreenPos();
    ImGui::SetNextItemWidth(font * 6);
    if (ImGui::BeginCombo("##country", label.c_str()))
    {
        for (std::size_t i = 0; i < client.countries.size(); ++i)
        {
            ImGui::PushID(static_cast<int>(i));
            const auto selected = static_cast<int>(i) == client.pick;
            if (ImGui::Selectable("##c", selected))
                client.pick = static_cast<int>(i);
            const auto min = ImGui::GetItemRectMin();
            DrawFlag(ImGui::GetWindowDrawList(), { min.x, min.y + (ImGui::GetTextLineHeight() - flag.y) * 0.5f }, flag, client.countries[i]);
            ImGui::GetWindowDrawList()->AddText({ min.x + flag.x + 4, min.y }, ImGui::GetColorU32(ImGuiCol_Text), client.countries[i].c_str());
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    {
        const auto pad = ImGui::GetStyle().FramePadding;
        DrawFlag(ImGui::GetWindowDrawList(), { comboAt.x + pad.x, comboAt.y + pad.y + (ImGui::GetTextLineHeight() - flag.y) * 0.5f }, flag, picked);
    }
    ImGui::SameLine();
    if (ImGui::Button("Open its packed files", { font * 12 - font * 6 - ImGui::GetStyle().ItemSpacing.x + font * 6, 0 }))
    {
        ImGui::CloseCurrentPopup();
        Request(After::OpenBinaries, client.root / app::PathFromUtf8(picked));
    }
    ImGui::SameLine();
    ImGui::TextDisabled("View or edit one country's item_proto / mob_proto as they are.");

    ImGui::Separator();
    if (ImGui::Button("Cancel", { font * 8, 0 }) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::ImportLocales(const std::filesystem::path& clientDir)
{
    const auto picked = clientDir.empty()
        ? PickFolder(window_, L"Pick the client's locale folder (the one with de, it, ... in it) or the pack folder that has it")
        : std::optional<std::filesystem::path>(clientDir);
    if (!picked)
        return;
    const auto dest = PickFolder(window_, L"Pick the folder for the shared txt files and the country names");
    if (!dest)
        return;
    // The profile picked here; with no folder open, the one the destination resolves to.
    auto profile = profile_;
    auto profileSearch = search_;
    std::shared_ptr<Schema> schema;
    if (schema_)
        schema = std::make_shared<Schema>(app::LoadProfileSchema(profile_.id.builtin ? "builtin:" + profile_.id.name : PathToUtf8(profile_.id.file), search_, &profile));
    else
    {
        const auto workspace = app::ResolveWorkspace(*dest, *dest, std::nullopt, std::nullopt);
        schema = std::make_shared<Schema>(app::LoadProfileSchema(workspace.ref, workspace.search, &profile));
        profileSearch = workspace.search;
    }
    // The country names files are written the way the destination names them.
    app::ApplyCountryNames(*schema, app::ResolveWorkspace(*dest, *dest, std::nullopt, std::nullopt).config);
    std::vector<const Proto*> protos;
    for (const auto& proto : schema->Protos())
        if (proto.binary)
            protos.push_back(&proto);
    // A pack folder with the countries in its locale subfolder is fine too.
    const auto client = std::optional<std::filesystem::path>(app::ClientLocaleRoot(*picked, protos));
    auto countries = app::DetectCountries(*client, protos, app::CountryFiles::Binary);
    if (countries.empty())
        throw std::runtime_error("no country folders with " + profile.id.name + " binaries in " + PathToUtf8(*picked)
            + " (nor in its locale folder)");

    // The destination must reopen with the profile the client is read with.
    std::error_code ec;
    const auto config = *dest / L"eterproto.json";
    const auto hasConfig = std::filesystem::exists(config, ec);
    if (hasConfig)
    {
        const auto workspace = app::ResolveWorkspace(*dest, *dest, std::nullopt, std::nullopt);
        const auto there = app::ResolveProfile(workspace.ref, workspace.search);
        const auto same = there.builtin || profile.id.builtin ? there.builtin == profile.id.builtin && _stricmp(there.name.c_str(), profile.id.name.c_str()) == 0
                                                              : std::filesystem::equivalent(there.file, profile.id.file, ec);
        if (!same)
            throw std::runtime_error("The destination uses profile " + there.name + "; pick " + there.name + " here or choose another folder.");
    }
    // How the destination's own eterproto.json must name the profile: a name only when that name finds it from there.
    const auto search = app::ResolveWorkspace(*dest, *dest, std::nullopt, std::nullopt).search;

    app::UnpackOptions options;
    options.in = *client;
    options.out = *dest;
    options.dryRun = true;
    const auto preview = app::MultiUnpack(protos, countries, options);
    constexpr std::size_t kShownLines = 30;
    std::vector<std::string> lines;
    for (const auto& result : preview)
        for (const auto& line : result.report.lines)
            lines.push_back(line);
    std::string text = "Read " + std::to_string(countries.size()) + " countries from " + PathToUtf8(*client) + " with profile " + profile.id.name
        + ". Convert writes the shared txt files and a names file per country to " + PathToUtf8(*dest) + " (files there keep a .bak copy)"
        + (hasConfig ? "" : ", and an eterproto.json naming the profile") + ".\n\n";
    for (std::size_t i = 0; i < lines.size() && i < kShownLines; ++i)
        text += lines[i] + "\n";
    if (lines.size() > kShownLines)
        text += "... " + std::to_string(lines.size() - kShownLines) + " more lines\n";
    import_ = Import{ *client, *dest, std::move(countries), app::ProfileReference(profile.id, search, *dest), !hasConfig, std::move(schema) };
    modalText_ = std::move(text);
    modal_ = "Unpack client locales";
}

void App::RunImport()
{
    const auto import = std::move(*import_);
    import_.reset();
    std::vector<const Proto*> protos;
    for (const auto& proto : import.schema->Protos())
        if (proto.binary)
            protos.push_back(&proto);
    app::UnpackOptions options;
    options.in = import.client;
    options.out = import.dest;
    const auto results = app::MultiUnpack(protos, import.countries, options);
    for (const auto& result : results)
        if (result.exit != 0)
        {
            std::string lines;
            for (const auto& line : result.report.lines)
                lines += line + "\n";
            throw std::runtime_error("Unpacking stopped:\n" + lines);
        }
    if (import.writeConfig)
        app::SetWorkspaceSchema(import.dest / L"eterproto.json", import.ref);
    if (OpenFolder(import.dest))
        saveMessage_ = "unpacked " + std::to_string(import.countries.size()) + " countries into " + PathToUtf8(import.dest);
}

bool App::PlainFolder() const
{
    if (tabs_.empty() || binary_ || !countries_.empty())
        return false;
    // A txt opened by itself under another name (item_proto (1).txt) is not what pack reads from the folder.
    std::error_code ec;
    return std::all_of(tabs_.begin(), tabs_.end(), [&](const ProtoTab& tab) {
        return std::filesystem::equivalent(tab.source->TextFile(), folder_ / app::PathFromUtf8(tab.proto->txtFile), ec);
    });
}

void App::RunFolder(After what)
{
    if (!PlainFolder())
        return;
    // The same run as eterproto-cli in this folder: its eterproto.json layers, write settings and SQL connection.
    const auto workspace = app::ResolveWorkspace(folder_, folder_, std::nullopt, std::nullopt);
    app::Options options;
    options.command = what == After::ExportSql ? app::Command::Convert : app::Command::Pack;
    options.from = what == After::PackDatabase ? app::Format::Sql : app::Format::Text;
    options.to = what == After::ExportSql ? app::Format::Sql : app::Format::Bin;
    options.in = folder_;
    options.out = folder_;
    options.outGiven = true;
    std::vector<std::string> lines;
    std::vector<std::string> warnings;
    const auto writes = options.to == app::Format::Bin ? app::WriteOptionsFor(*schema_, {}, std::nullopt, workspace.config, profile_.id.name, search_, &warnings)
                                                       : std::map<std::string, app::WriteOptions>{};
    for (const auto& warning : warnings)
        lines.push_back("warning: " + warning);
    std::size_t files = 0;
    std::string failed;   // the protos that wrote nothing
    for (const auto& tab : tabs_)
    {
        const auto& proto = *tab.proto;
        if (options.to == app::Format::Bin && !proto.binary)
            continue;
        app::Report report;
        const auto write = writes.find(proto.name);
        const auto exit = app::RunProto(proto, options, workspace.config.sql, workspace.search.exeDir, write != writes.end() ? write->second : app::WriteOptions{}, report);
        if (exit != 0)
            failed += (failed.empty() ? "" : ", ") + proto.name + "_proto";
        files += report.written.size();
        lines.insert(lines.end(), report.lines.begin(), report.lines.end());
    }
    const char* const title = what == After::Pack ? "Pack" : what == After::ExportSql ? "Export SQL" : "Pack from database";
    const auto summary = "wrote " + std::to_string(files) + (files == 1 ? " file" : " files") + (failed.empty() ? "" : "; " + failed + " not written (see below)");
    constexpr std::size_t kShownLines = 30;
    std::string text = std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(summary[0])))) + summary.substr(1) + " in " + PathToUtf8(folder_) + ".\n\n";
    for (std::size_t i = 0; i < lines.size() && i < kShownLines; ++i)
        text += lines[i] + "\n";
    if (lines.size() > kShownLines)
        text += "... " + std::to_string(lines.size() - kShownLines) + " more lines\n";
    modalText_ = std::move(text);
    modal_ = title;
    saveMessage_ = std::string(title) + ": " + summary;
}

void App::CopyRows(ProtoTab& tab, app::SnippetFormat format)
{
    const auto& table = tab.Table();
    std::vector<std::size_t> rows;
    for (const auto row : tab.view)
        if (row < tab.selected.size() && tab.selected[row] && !table.Deleted(row))
            rows.push_back(row);
    if (rows.empty() && tab.current < table.Size() && !table.Deleted(tab.current))
        rows.push_back(tab.current);
    if (rows.empty())
    {
        saveMessage_ = "click the rows to copy first (Ctrl or Shift for more)";
        return;
    }
    const auto bytes = app::RowsSnippet(table, rows, format, sql_.value_or(app::SqlConfig{}));
    // The clipboard takes UTF-8: NAME is CP949, LOCALE_NAME the session's code page, SQL is ASCII (text in hex).
    const auto utf8 = format == app::SnippetFormat::Text ? app::DecodeToUtf8(bytes, codepages_.text)
        : format == app::SnippetFormat::Names            ? app::DecodeToUtf8(bytes, codepages_.locale)
                                                         : bytes;
    ImGui::SetClipboardText(utf8.c_str());
    const char* const what = format == app::SnippetFormat::Text ? "txt lines" : format == app::SnippetFormat::Names ? "names lines" : "SQL";
    saveMessage_ = "copied " + std::to_string(rows.size()) + (rows.size() == 1 ? " row as " : " rows as ") + what;
}

void App::NewRow(ProtoTab& tab)
{
    const auto& proto = *tab.proto;
    if (proto.key == kNoColumn)
        return;
    auto& table = tab.Table();
    if (tab.draft != kNoColumn && tab.draft < table.Size() && !table.Deleted(tab.draft))
    {
        JumpTo(tab, tab.draft);
        saveMessage_ = "finish the new row first: the check mark under the grid adds it, the cross drops it";
        return;
    }
    const auto taken = app::TakenKeys(table);
    // The first free vnum after the current row, else after the last one.
    std::int64_t from = 0;
    if (tab.current < table.Size() && !table.Deleted(tab.current))
        from = table.At(tab.current)[proto.key].number;
    else
        for (const auto& span : taken)
            from = std::max(from, span.last);
    auto key = app::NextFreeKey(taken, from);
    if (!key)
        key = app::NextFreeKey(taken, 0);
    if (!key)
        throw std::runtime_error("no free vnum left");
    auto fresh = proto.MakeRow();
    fresh[proto.key].number = *key;
    tab.draft = table.Add(std::move(fresh));
    RefreshView(tab);
    JumpTo(tab, tab.draft);
    saveMessage_ = "new row " + std::to_string(*key) + ": fill it in, then the check mark under the grid adds it (the cross drops it)";
}

void App::CommitDraft(ProtoTab& tab)
{
    if (tab.draft == kNoColumn)
        return;
    const auto row = tab.draft;
    tab.draft = kNoColumn;
    RefreshView(tab);
    auto& table = tab.Table();
    if (row >= table.Size() || table.Deleted(row))
        return;
    if (std::find(tab.view.begin(), tab.view.end(), row) != tab.view.end())
        JumpTo(tab, row);
    if (tab.proto->key != kNoColumn)
        saveMessage_ = "added row " + std::to_string(table.At(row)[tab.proto->key].number);
}

void App::CancelDraft(ProtoTab& tab)
{
    if (tab.draft == kNoColumn)
        return;
    const auto row = tab.draft;
    tab.draft = kNoColumn;
    auto& table = tab.Table();
    if (row < table.Size() && !table.Deleted(row))
        table.Delete(row);
    RefreshView(tab);
    saveMessage_ = "new row dropped";
}

void App::ReloadFiles()
{
    Request(After::Reload);
}

void App::CopyGridRows(ProtoTab& tab, const std::vector<std::size_t>& order)
{
    const auto& table = tab.Table();
    std::vector<std::size_t> rows;
    for (const auto row : tab.view)
        if (row < tab.selected.size() && tab.selected[row] && !table.Deleted(row))
            rows.push_back(row);
    if (rows.empty() && tab.current < table.Size() && !table.Deleted(tab.current))
        rows.push_back(tab.current);
    if (rows.empty() || order.empty())
        return;
    std::string text;
    std::vector<std::string> cells;
    for (const auto row : rows)
    {
        cells.clear();
        for (const auto column : order)
            cells.push_back(Display(tab, row, column));
        text += app::TsvClipLine(cells);
        text += "\r\n";
    }
    ImGui::SetClipboardText(text.c_str());
    saveMessage_ = "copied " + std::to_string(rows.size()) + (rows.size() == 1 ? " row" : " rows") + " (tab-separated; Ctrl+V pastes them as new rows)";
}

void App::PasteGrid(ProtoTab& tab, const std::vector<std::size_t>& order, std::size_t column)
{
    const char* const clip = ImGui::GetClipboardText();
    if (!clip || !*clip || order.empty())
        return;
    auto lines = app::ParseTsvClip(clip);
    // A header line (the shown columns' names) is skipped.
    if (!lines.empty() && lines.front().size() == order.size())
    {
        auto header = true;
        for (std::size_t i = 0; i < order.size() && header; ++i)
            header = lines.front()[i] == ColumnName(tab, order[i]);
        if (header)
            lines.erase(lines.begin());
    }
    if (lines.empty())
        return;

    auto& table = tab.Table();
    const auto& proto = *tab.proto;
    std::size_t refused = 0;
    std::string firstRefusal;
    const auto write = [&](std::size_t row, std::size_t target, const std::string& text) {
        if (const auto why = WriteCellText(*this, tab, row, target, text); why && refused++ == 0)
            firstRefusal = ColumnName(tab, target) + ": " + *why;
    };
    const auto refusals = [&] {
        return refused == 0 ? std::string() : "; " + std::to_string(refused) + (refused == 1 ? " cell" : " cells") + " refused (" + firstRefusal + ")";
    };
    const auto asRows = order.size() > 1 && std::all_of(lines.begin(), lines.end(), [&](const auto& line) { return line.size() == order.size(); });

    if (asRows)
    {
        CommitDraft(tab);
        std::vector<std::size_t> added;
        std::string moved;
        table.Begin();
        try
        {
            for (const auto& line : lines)
            {
                const auto row = table.Add(proto.MakeRow());
                added.push_back(row);
                for (std::size_t i = 0; i < order.size(); ++i)
                    write(row, order[i], line[i]);
            }
            // Vnums other rows hold: the pasted rows move together to the nearest free ones, like Duplicate rows.
            if (proto.key != kNoColumn)
            {
                const auto taken = app::TakenKeys(table, added);
                const auto group = app::GroupKeys(table, added);
                if (app::FirstTaken(taken, group, 0))
                {
                    const auto low = std::min_element(group.begin(), group.end(), [](const auto& a, const auto& b) { return a.first < b.first; })->first;
                    const auto step = proto.Find("refined_vnum") != kNoColumn && low % 10 == 0 ? 10 : 1;
                    if (const auto shift = app::NearestFreeShift(taken, group, step))
                    {
                        app::ShiftKeys(table, added, *shift);
                        moved = "; their vnums were taken, so they start at " + std::to_string(low + *shift);
                    }
                }
            }
        }
        catch (...)
        {
            table.Commit();
            throw;
        }
        table.Commit();
        RefreshView(tab);
        JumpTo(tab, added.front());
        for (const auto row : added)
            if (row < tab.selected.size())
                tab.selected[row] = 1;
        saveMessage_ = "pasted " + std::to_string(added.size()) + (added.size() == 1 ? " row" : " rows") + moved + refusals();
        return;
    }

    // A block of cells from the current one: right along the shown columns, down along the shown rows.
    const auto first = std::find(tab.view.begin(), tab.view.end(), tab.current);
    const auto left = std::find(order.begin(), order.end(), column);
    if (first == tab.view.end() || left == order.end())
        return;
    const auto rows = std::vector<std::size_t>(first, tab.view.end());
    std::size_t cells = 0;
    table.Begin();
    try
    {
        for (std::size_t l = 0; l < lines.size() && l < rows.size(); ++l)
            for (std::size_t c = 0; c < lines[l].size() && left + static_cast<std::ptrdiff_t>(c) != order.end(); ++c)
            {
                write(rows[l], *(left + static_cast<std::ptrdiff_t>(c)), lines[l][c]);
                ++cells;
            }
    }
    catch (...)
    {
        table.Commit();
        throw;
    }
    table.Commit();
    saveMessage_ = "pasted " + std::to_string(cells) + (cells == 1 ? " cell" : " cells") + refusals();
}

void App::DuplicateRow(ProtoTab& tab)
{
    const auto& table = tab.Table();
    const auto key = tab.proto->key;
    dupRows_.clear();
    for (const auto row : tab.view)
        if (row < tab.selected.size() && tab.selected[row] && !table.Deleted(row))
            dupRows_.push_back(row);
    if (dupRows_.empty() && tab.current < table.Size() && !table.Deleted(tab.current))
        dupRows_.push_back(tab.current);
    if (dupRows_.empty() || key == kNoColumn)
        return;
    std::stable_sort(dupRows_.begin(), dupRows_.end(), [&](std::size_t a, std::size_t b) { return table.At(a)[key].number < table.At(b)[key].number; });
    // Items move by tens when the group starts on a ten: Sword+0..+9 lands on another +0..+9.
    dupByTens_ = tab.proto->Find("refined_vnum") != kNoColumn && table.At(dupRows_.front())[key].number % 10 == 0;
    FindDuplicateTarget(tab);
    modal_ = "Duplicate rows";
}

void App::AskDeleteRows(ProtoTab& tab)
{
    const auto& table = tab.Table();
    const auto any = (tab.current < table.Size() && !table.Deleted(tab.current))
        || std::any_of(tab.selected.begin(), tab.selected.end(), [](char s) { return s != 0; });
    if (any)
        modal_ = "Delete rows?";
}

void App::DrawDeleteRows()
{
    if (!ImGui::BeginPopupModal("Delete rows?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    auto* const tab = ActiveTab();
    std::vector<std::size_t> rows;
    if (tab)
    {
        const auto& table = tab->Table();
        for (const auto row : tab->view)
            if (row < tab->selected.size() && tab->selected[row] && !table.Deleted(row))
                rows.push_back(row);
        if (rows.empty() && tab->current < table.Size() && !table.Deleted(tab->current))
            rows.push_back(tab->current);
    }
    if (rows.empty())
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const auto& table = tab->Table();
    const auto key = tab->proto->key;
    std::string vnums;
    for (std::size_t i = 0; i < rows.size() && i < 8 && key != kNoColumn; ++i)
        vnums += (i ? ", " : "") + std::to_string(table.At(rows[i])[key].number);
    if (rows.size() > 8)
        vnums += ", ... (" + std::to_string(rows.size() - 8) + " more)";
    ImGui::Text("Delete %zu %s?", rows.size(), rows.size() == 1 ? "row" : "rows");
    if (!vnums.empty())
        ImGui::TextDisabled("vnum %s", vnums.c_str());
    ImGui::TextDisabled("Ctrl+Z brings %s back until you close the folder.", rows.size() == 1 ? "it" : "them");
    ImGui::Separator();
    const ImVec2 button(ImGui::GetFontSize() * 8, 0);
    if (ImGui::Button("Delete", button) || ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))
    {
        ImGui::CloseCurrentPopup();
        Guard([&] { DeleteRows(*tab); });
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", button) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::FindDuplicateTarget(ProtoTab& tab)
{
    const auto group = app::GroupKeys(tab.Table(), dupRows_);
    const auto shift = app::NearestFreeShift(app::TakenKeys(tab.Table()), group, dupByTens_ ? 10 : 1);
    dupFirst_ = group.front().first + shift.value_or(0);
}

void App::DrawDuplicateRows()
{
    if (!ImGui::BeginPopupModal("Duplicate rows", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    auto* const tab = ActiveTab();
    const auto valid = tab && !dupRows_.empty() && tab->proto->key != kNoColumn
        && std::all_of(dupRows_.begin(), dupRows_.end(), [&](std::size_t row) { return row < tab->Table().Size() && !tab->Table().Deleted(row); });
    if (!valid)
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    auto& table = tab->Table();
    const auto& proto = *tab->proto;
    const auto font = ImGui::GetFontSize();
    const auto group = app::GroupKeys(table, dupRows_);
    const auto taken = app::TakenKeys(table);
    const auto low = group.front().first;
    std::int64_t high = low;
    for (const auto& span : group)
        high = std::max(high, span.last);
    const auto refined = proto.Find("refined_vnum") != kNoColumn;

    ImGui::Text("%zu %s, vnum %lld-%lld: copied with every value and name, under new vnums.", dupRows_.size(),
        dupRows_.size() == 1 ? "row" : "rows", static_cast<long long>(low), static_cast<long long>(high));
    ImGui::SetNextItemWidth(font * 8);
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere();
    ImGui::InputScalar("First new vnum", ImGuiDataType_S64, &dupFirst_);
    ImGui::SameLine();
    if (ImGui::Button("Nearest free"))
        FindDuplicateTarget(*tab);
    ImGui::SetItemTooltip("The free vnums nearest to these rows, keeping the gaps between them.");
    if (refined && ImGui::Checkbox("In steps of 10 (+0..+9 stay +0..+9)", &dupByTens_))
        FindDuplicateTarget(*tab);

    const auto shift = dupFirst_ - low;
    std::string problem;
    if (shift == 0)
        problem = "These are the rows' own vnums: pick another one.";
    else if (low + shift < 1 || high + shift > 0xFFFFFFFFll)
        problem = "The new vnums must be between 1 and 4294967295.";
    else if (const auto busy = app::FirstTaken(taken, group, shift))
        problem = "vnum " + std::to_string(*busy) + " is already taken.";
    if (!problem.empty())
        ImGui::TextColored(IssueTextColour(), "%s", problem.c_str());
    else
        ImGui::TextColored(Rgb(CurrentTheme().ok), "New vnums %lld-%lld: all free.", static_cast<long long>(low + shift),
            static_cast<long long>(high + shift));
    if (refined)
        ImGui::TextDisabled("A refined vnum that points at one of these rows moves with it: the copied chain refines into itself.");

    // The first rows, old -> new.
    const auto nameColumn = proto.locale != kNoColumn ? proto.locale : proto.localeFallback;
    if (ImGui::BeginTable("##dup", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg))
    {
        const auto shown = std::min<std::size_t>(dupRows_.size(), 8);
        for (std::size_t i = 0; i < shown; ++i)
        {
            const auto& row = table.At(dupRows_[i]);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%lld", static_cast<long long>(row[proto.key].number));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(problem.empty() ? "->" : "  ");
            ImGui::TableNextColumn();
            ImGui::Text("%lld  %s", static_cast<long long>(row[proto.key].number + shift),
                nameColumn != kNoColumn ? app::DecodeToUtf8(row[nameColumn].text, codepages_.locale).c_str() : "");
        }
        ImGui::EndTable();
        if (dupRows_.size() > shown)
            ImGui::TextDisabled("... and %zu more", dupRows_.size() - shown);
    }

    ImGui::Separator();
    const ImVec2 button(font * 8, 0);
    ImGui::BeginDisabled(!problem.empty());
    if (ImGui::Button("Duplicate", button) || (problem.empty() && ImGui::IsKeyPressed(ImGuiKey_Enter)))
    {
        ImGui::CloseCurrentPopup();
        Guard([&] {
            const auto added = app::DuplicateRows(table, dupRows_, shift);
            JumpTo(*tab, added.front());
            for (const auto row : added)
                if (row < tab->selected.size())
                    tab->selected[row] = 1;
            saveMessage_ = "duplicated " + std::to_string(added.size()) + (added.size() == 1 ? " row" : " rows") + " to vnum "
                + std::to_string(low + shift) + "-" + std::to_string(high + shift);
        });
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", button) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::DeleteRows(ProtoTab& tab)
{
    auto& table = tab.Table();
    std::vector<std::size_t> rows;
    for (const auto row : tab.view)
        if (row < tab.selected.size() && tab.selected[row] && !table.Deleted(row))
            rows.push_back(row);
    if (rows.empty() && tab.current < table.Size() && !table.Deleted(tab.current))
        rows.push_back(tab.current);
    if (rows.empty())
        return;
    // The first row shown after the last deleted one stays current, else the one before the first.
    auto next = kNoColumn;
    const auto last = std::find(tab.view.begin(), tab.view.end(), rows.back());
    for (auto it = last; it != tab.view.end(); ++it)
        if (std::find(rows.begin(), rows.end(), *it) == rows.end())
        {
            next = *it;
            break;
        }
    if (next == kNoColumn)
        for (auto it = std::find(tab.view.begin(), tab.view.end(), rows.front()); it != tab.view.begin();)
            if (--it, std::find(rows.begin(), rows.end(), *it) == rows.end())
            {
                next = *it;
                break;
            }
    table.Begin();
    for (const auto row : rows)
        table.Delete(row);
    table.Commit();
    std::fill(tab.selected.begin(), tab.selected.end(), 0);
    tab.current = tab.anchor = next;
    if (next != kNoColumn)
        tab.selected[next] = 1;
    saveMessage_ = "deleted " + std::to_string(rows.size()) + (rows.size() == 1 ? " row" : " rows") + "; Ctrl+Z undoes it";
}

void App::DrawRecentMenu()
{
    if (!ImGui::BeginMenu("Recent", !settings_.recent.empty()))
        return;
    for (const auto& recent : std::vector<std::string>(settings_.recent))
    {
        std::error_code ec;
        const auto missing = !std::filesystem::exists(app::PathFromUtf8(recent), ec);
        const auto profile = settings_.recentProfiles.find(recent);
        const auto shortcut = missing ? std::string("(missing)") : profile != settings_.recentProfiles.end() ? profile->second : std::string();
        if (ImGui::MenuItem(recent.c_str(), shortcut.c_str(), false, !missing))
            Guard([&] { OpenRecent(recent); });
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Clear recent"))
    {
        settings_.ClearRecent();
        settings_.Save();
    }
    ImGui::EndMenu();
}

void App::OpenRecent(const std::string& path)
{
    OpenPath(app::PathFromUtf8(path));
}

void App::DrawStart()
{
    const auto& t = CurrentTheme();
    const auto em = ImGui::GetFontSize();
    const auto& style = ImGui::GetStyle();
    // The band may scroll with the screen, but never over the menu bar above it.
    const auto menuBottom = ImGui::GetCursorScreenPos().y - style.WindowPadding.y;
    ImGui::BeginChild("start", { 0, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() });
    auto* const draw = ImGui::GetWindowDrawList();
    const auto origin = ImGui::GetCursorScreenPos();
    const auto avail = ImGui::GetContentRegionAvail();
    const auto width = std::min(avail.x - em * 2, em * 60);
    const auto left = origin.x + std::max(em, (avail.x - width) * 0.5f);
    auto* const body = ImGui::GetFont();
    auto* const label = SmallFont();   // "small" is a Windows macro
    auto* const bold = BoldFont();
    auto* const icons = IconFont();
    const auto text = [&](ImFont* font, ImVec2 at, unsigned colour, const char* s, float wrap = 0.0f, float alpha = 1.0f) {
        draw->AddText(font, font->FontSize, at, Col(colour, alpha), s, nullptr, wrap);
    };
    const auto icon = [&](Icon which, float size, ImVec2 centre, unsigned colour) {
        const auto* const glyph = IconGlyph(which);
        const auto extent = icons->CalcTextSizeA(size, FLT_MAX, 0.0f, glyph);
        draw->AddText(icons, size, { std::floor(centre.x - extent.x * 0.5f), std::floor(centre.y - extent.y * 0.5f) }, Col(colour), glyph);
    };

    // The band across the window under the menu, in the theme's two band colours.
    const auto bandTop = origin.y - style.WindowPadding.y;
    const auto bandBottom = bandTop + em * 12.5f;
    {
        const auto* const viewport = ImGui::GetMainViewport();
        draw->PushClipRect({ viewport->WorkPos.x, menuBottom }, { viewport->WorkPos.x + viewport->WorkSize.x, viewport->WorkPos.y + viewport->WorkSize.y });
        draw->AddRectFilledMultiColor({ viewport->WorkPos.x, bandTop }, { viewport->WorkPos.x + viewport->WorkSize.x, bandBottom }, Col(t.bandFrom),
            Col(t.bandTo), Col(t.bandTo), Col(t.bandFrom));
        draw->AddLine({ viewport->WorkPos.x, bandBottom }, { viewport->WorkPos.x + viewport->WorkSize.x, bandBottom }, Col(t.line));
        draw->PopClipRect();
    }
    const auto logo = em * 4.75f;
    const ImVec2 logoMin{ left, bandBottom - em * 1.9f - logo };
    draw->AddRectFilled(logoMin, { logoMin.x + logo, logoMin.y + logo }, Col(t.accent), em * 1.25f);
    icon(Icon::Box, em * 2.5f, { logoMin.x + logo * 0.5f, logoMin.y + logo * 0.5f }, t.onAccent);
    {
        auto* const title = TitleFont();
        const auto x = logoMin.x + logo + em * 1.4f;
        const auto subtitleY = bandBottom - em * 1.9f - body->FontSize;
        const auto titleY = subtitleY - em * 0.5f - title->FontSize;
        text(title, { x, titleY }, t.text, "EterProto ");
        const auto first = title->CalcTextSizeA(title->FontSize, FLT_MAX, 0.0f, "EterProto ").x;
        text(title, { x + first, titleY }, t.accentText, "ReMIX");
        const auto titleWidth = first + title->CalcTextSizeA(title->FontSize, FLT_MAX, 0.0f, "ReMIX").x;
        auto* const mono = MonoFont();
        const auto version = mono->CalcTextSizeA(mono->FontSize, FLT_MAX, 0.0f, ETERPROTO_VERSION);
        const ImVec2 pillMin{ x + titleWidth + em * 0.75f, titleY + (title->FontSize - version.y) * 0.5f - em * 0.2f };
        const ImVec2 pillMax{ pillMin.x + version.x + em * 1.1f, pillMin.y + version.y + em * 0.4f };
        draw->AddRectFilled(pillMin, pillMax, Col(t.raised), em);
        draw->AddRect(pillMin, pillMax, Col(t.line), em);
        text(mono, { pillMin.x + em * 0.55f, pillMin.y + em * 0.2f }, t.muted, ETERPROTO_VERSION);
        text(body, { x, subtitleY }, t.text2, "Edit item_proto and mob_proto: txt files, client binaries and SQL, in one place.");
    }

    // The four ways in, as cards; the first one filled with the accent.
    struct Action
    {
        const char* title;
        const char* hint;
        const char* key;
        Icon icon;
        After after;   // None: pick a file
    };
    static constexpr Action kActions[] = {
        { "Open folder", "A workspace with item_proto.txt and mob_proto.txt, or a country layout.", "Ctrl+O", Icon::FolderOpen, After::Pick },
        { "Open file", "A packed item_proto / mob_proto, one of their txt files or a names file.", "", Icon::File, After::None },
        { "New workspace", "Empty txt files of a profile, ready to fill from scratch.", "Ctrl+N", Icon::FilePlus, After::New },
        { "Unpack client locales", "Every country of a client into one shared txt and the names per country.", "", Icon::Globe, After::Import },
    };
    const auto gap = em * 0.875f;
    const auto cardsTop = bandBottom + em * 1.75f;
    const ImVec2 card((width - gap * 3) / 4, em * 10.5f);
    const auto pad = em;
    for (std::size_t i = 0; i < std::size(kActions); ++i)
    {
        const auto& action = kActions[i];
        const auto primary = i == 0;
        const ImVec2 min{ left + static_cast<float>(i) * (card.x + gap), cardsTop };
        const ImVec2 max{ min.x + card.x, min.y + card.y };
        ImGui::SetCursorScreenPos(min);
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::InvisibleButton("##action", card))
            Guard([&] {
                if (action.after != After::None)
                    Request(action.after);
                else if (const auto file = PickFile(window_, L"Open item_proto / mob_proto (packed), their .txt or a names file"))
                    OpenPath(*file);
            });
        ImGui::PopID();
        const auto hovered = ImGui::IsItemHovered();
        const auto rounding = em * 0.75f;
        draw->AddRectFilled(min, max, Col(primary ? t.accent : hovered ? t.raised : t.panel), rounding);
        if (primary && hovered)
            draw->AddRectFilled(min, max, Col(0xffffff, 0.08f), rounding);
        draw->AddRect(min, max, primary ? Col(t.accent) : hovered ? Col(t.accent, 0.6f) : Col(t.line), rounding);
        const auto ink = primary ? t.onAccent : t.text;
        const auto soft = primary ? t.onAccent : t.muted;
        // A narrow window: the card's text stays inside it.
        draw->PushClipRect(min, max, true);
        const auto tile = em * 2.25f;
        const ImVec2 tileMin{ min.x + pad, min.y + pad };
        draw->AddRectFilled(tileMin, { tileMin.x + tile, tileMin.y + tile }, primary ? Col(0x000000, 0.14f) : Col(t.raised), em * 0.625f);
        icon(action.icon, em * 1.2f, { tileMin.x + tile * 0.5f, tileMin.y + tile * 0.5f }, primary ? t.onAccent : t.accentText);
        const auto titleY = tileMin.y + tile + em * 0.625f;
        text(bold, { min.x + pad, titleY }, ink, action.title);
        text(label, { min.x + pad, titleY + bold->FontSize + em * 0.5f }, soft, action.hint, card.x - pad * 2, primary ? 0.85f : 1.0f);
        if (*action.key)
            text(MonoFont(), { min.x + pad, max.y - pad - MonoFont()->FontSize }, soft, action.key, 0.0f, primary ? 0.85f : 1.0f);
        draw->PopClipRect();
    }

    // Recent folders and files on the left, the look on the right.
    const auto lowTop = cardsTop + card.y + em * 1.6f;
    const auto sideWidth = em * 18.75f;
    const auto columnGap = em * 1.25f;
    const auto recentWidth = width - sideWidth - columnGap;
    const auto listTop = lowTop + label->FontSize + em * 0.6f;
    const auto bottom = origin.y + avail.y - em * 0.5f;
    text(label, { left, lowTop }, t.muted, "RECENT");
    {
        const char* const hint = "or drop a folder or file on the window";
        const auto hintWidth = label->CalcTextSizeA(label->FontSize, FLT_MAX, 0.0f, hint).x;
        // Only where it doesn't run into RECENT and Clear (a narrow window).
        if (left + recentWidth - hintWidth > left + label->CalcTextSizeA(label->FontSize, FLT_MAX, 0.0f, "RECENT  Clear").x + em * 2)
            text(label, { left + recentWidth - hintWidth, lowTop }, t.muted, hint);
        if (!settings_.recent.empty())
        {
            const char* const clear = "Clear";
            const auto clearAt = ImVec2{ left + label->CalcTextSizeA(label->FontSize, FLT_MAX, 0.0f, "RECENT").x + em, lowTop };
            ImGui::SetCursorScreenPos(clearAt);
            const auto size = label->CalcTextSizeA(label->FontSize, FLT_MAX, 0.0f, clear);
            if (ImGui::InvisibleButton("##clear", size))
            {
                settings_.ClearRecent();
                settings_.Save();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Empty the list (the files stay)");
            text(label, clearAt, ImGui::IsItemHovered() ? t.accentText : t.muted, clear, 0.0f, 0.8f);
        }
    }
    const auto rounding = em * 0.75f;
    ImGui::SetCursorScreenPos({ left, listTop });
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgb(t.panel));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, rounding);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0, 0 });
    ImGui::BeginChild("recent", { recentWidth, std::max(em * 4, bottom - listTop) }, ImGuiChildFlags_Borders);
    {
        auto* const list = ImGui::GetWindowDrawList();
        const auto rowHeight = em * 3.4f;
        if (settings_.recent.empty())
        {
            ImGui::SetCursorPos({ em, em });
            ImGui::TextDisabled("Nothing opened yet: the folders and files you open show up here.");
        }
        const auto recents = settings_.recent;
        for (std::size_t i = 0; i < recents.size(); ++i)
        {
            const auto& recent = recents[i];
            const auto path = app::PathFromUtf8(recent);
            std::error_code ec;
            const auto exists = std::filesystem::exists(path, ec);
            const auto isFolder = exists && std::filesystem::is_directory(path, ec);
            const auto profile = settings_.recentProfiles.find(recent);
            ImGui::PushID(static_cast<int>(i));
            const auto rowMin = ImGui::GetCursorScreenPos();
            const auto inner = ImGui::GetContentRegionAvail().x;
            const auto removeSize = ImGui::GetFrameHeight();
            const auto flags = ImGuiSelectableFlags_AllowOverlap | (exists ? ImGuiSelectableFlags_None : ImGuiSelectableFlags_Disabled);
            if (ImGui::Selectable("##open", false, flags, { inner, rowHeight }))
                Guard([&] { OpenRecent(recent); });
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", isFolder ? "Open this folder" : "Open this file");
            if (i > 0)
                list->AddLine(rowMin, { rowMin.x + inner, rowMin.y }, Col(t.line));
            const auto tile = em * 1.9f;
            const ImVec2 tileMin{ rowMin.x + em * 0.875f, rowMin.y + (rowHeight - tile) * 0.5f };
            list->AddRectFilled(tileMin, { tileMin.x + tile, tileMin.y + tile }, Col(t.raised), em * 0.5f);
            const auto* const glyph = IconGlyph(isFolder ? Icon::Folder : Icon::File);
            const auto glyphSize = ImGui::CalcTextSize(glyph);
            list->AddText({ std::floor(tileMin.x + (tile - glyphSize.x) * 0.5f), std::floor(tileMin.y + (tile - glyphSize.y) * 0.5f) },
                Col(i == 0 ? t.accentText : t.muted), glyph);
            const auto textX = tileMin.x + tile + em * 0.75f;
            const auto name = PathToUtf8(path.filename()) + (exists ? "" : "  (missing)");
            auto* const nameFont = FontHasGlyphs(bold, name) ? bold : body;
            const auto nameY = rowMin.y + (rowHeight - nameFont->FontSize - em * 1.1f) * 0.5f;
            list->AddText(nameFont, nameFont->FontSize, { textX, nameY }, Col(exists ? t.text : t.muted), name.c_str());
            auto* const pathFont = FontHasGlyphs(label, recent) ? label : body;
            // The tag: what was opened, and the profile it opened with.
            std::string tag = isFolder ? "folder" : path.extension() == ".txt" ? (recent.find("names") != std::string::npos ? "names" : "txt") : "packed";
            if (profile != settings_.recentProfiles.end())
                tag += " \xC2\xB7 " + profile->second;
            const auto tagSize = label->CalcTextSizeA(label->FontSize, FLT_MAX, 0.0f, tag.c_str());
            const auto tagRight = rowMin.x + inner - removeSize - em * 1.25f;
            const ImVec2 tagMin{ tagRight - tagSize.x - em, rowMin.y + (rowHeight - tagSize.y) * 0.5f - em * 0.15f };
            // The newest in the accent, like the Open folder card; the others quiet but readable.
            list->AddRectFilled(tagMin, { tagRight, tagMin.y + tagSize.y + em * 0.3f }, i == 0 ? Col(t.accent) : Col(t.raised), em);
            list->AddText(label, label->FontSize, { tagMin.x + em * 0.5f, tagMin.y + em * 0.15f }, Col(i == 0 ? t.onAccent : t.text2), tag.c_str());
            list->PushClipRect({ textX, rowMin.y }, { tagMin.x - em * 0.5f, rowMin.y + rowHeight }, true);
            list->AddText(pathFont, pathFont->FontSize, { textX, nameY + nameFont->FontSize + em * 0.2f }, Col(t.muted), recent.c_str());
            list->PopClipRect();
            ImGui::SetCursorScreenPos({ rowMin.x + inner - removeSize - em * 0.5f, rowMin.y + (rowHeight - removeSize) * 0.5f });
            ImGui::PushStyleColor(ImGuiCol_Button, Rgb(t.raised, 0.0f));
            if (IconButton("##remove", "", Icon::Cross))
            {
                settings_.RemoveRecent(recent);
                settings_.Save();
            }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Remove from the list (the files stay)");
            ImGui::SetCursorScreenPos({ rowMin.x, rowMin.y + rowHeight });
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    // The look: themes in their own colours, and how cells are edited.
    const auto sideLeft = left + recentWidth + columnGap;
    text(label, { sideLeft, lowTop }, t.muted, "LOOK");
    const auto boxPad = em * 0.875f;
    const auto rowHeight = em * 2.0f;
    const auto rowGap = em * 0.3125f;
    // Auto first (Neon Noir's ground and accent beside Porcelain Rose's ground), then each theme.
    struct Choice
    {
        std::string_view id;
        const char* label;
        unsigned colours[3];
    };
    std::vector<Choice> choices;
    {
        const auto& dark = app::FindPalette("neon");
        const auto& light = app::FindPalette("porcelain");
        choices.push_back({ app::kAutoTheme, "Auto (system)", { dark.bg, dark.accent, light.bg } });
    }
    for (const auto& theme : Themes())
        choices.push_back({ theme.id, theme.label, { theme.bg, theme.accent, theme.gold } });
    const auto boxHeight = boxPad * 2 + static_cast<float>(choices.size()) * (rowHeight + rowGap) + em * 0.25f + label->FontSize + em * 0.5f
        + ImGui::GetFrameHeight() + em * 0.4f;
    const ImVec2 boxMin{ sideLeft, listTop };
    draw->AddRectFilled(boxMin, { boxMin.x + sideWidth, boxMin.y + boxHeight }, Col(t.panel), rounding);
    draw->AddRect(boxMin, { boxMin.x + sideWidth, boxMin.y + boxHeight }, Col(t.line), rounding);
    auto y = boxMin.y + boxPad;
    const auto rowWidth = sideWidth - boxPad * 2;
    for (const auto& choice : choices)
    {
        const ImVec2 min{ boxMin.x + boxPad, y };
        const ImVec2 max{ min.x + rowWidth, y + rowHeight };
        ImGui::SetCursorScreenPos(min);
        ImGui::PushID(choice.id.data(), choice.id.data() + choice.id.size());
        if (ImGui::InvisibleButton("##theme", { rowWidth, rowHeight }))
            UseTheme(choice.id);
        if (choice.id == app::kAutoTheme)
            ImGui::SetItemTooltip("Follows Windows: Neon Noir when apps are dark, Porcelain Rose when they are light");
        ImGui::PopID();
        const auto current = settings_.theme == choice.id;
        const auto hovered = ImGui::IsItemHovered();
        if (current)
            draw->AddRectFilled(min, max, Col(t.accent, 0.14f), em * 0.5f);
        else if (hovered)
            draw->AddRectFilled(min, max, Col(t.raised), em * 0.5f);
        draw->AddRect(min, max, current ? Col(t.accent, 0.6f) : Col(t.line), em * 0.5f);
        // Its ground, accent and highlight side by side.
        const auto swatch = em;
        const ImVec2 swatchMin{ min.x + em * 0.625f, min.y + (rowHeight - em * 1.4f) * 0.5f };
        const auto& colours = choice.colours;
        for (int k = 0; k < 3; ++k)
        {
            const ImVec2 a{ swatchMin.x + swatch * static_cast<float>(k), swatchMin.y };
            draw->AddRectFilled(a, { a.x + swatch, a.y + em * 1.4f }, Col(colours[k]), k == 0 ? em * 0.375f : k == 2 ? em * 0.375f : 0.0f,
                k == 0 ? ImDrawFlags_RoundCornersLeft : k == 2 ? ImDrawFlags_RoundCornersRight : ImDrawFlags_RoundCornersNone);
        }
        draw->AddRect(swatchMin, { swatchMin.x + swatch * 3, swatchMin.y + em * 1.4f }, Col(t.line), em * 0.375f);
        text(body, { swatchMin.x + swatch * 3 + em * 0.75f, min.y + (rowHeight - body->FontSize) * 0.5f }, t.text, choice.label);
        if (current)
        {
            const auto* const check = IconGlyph(Icon::Check);
            const auto checkSize = ImGui::CalcTextSize(check);
            draw->AddText({ max.x - em * 0.75f - checkSize.x, min.y + (rowHeight - checkSize.y) * 0.5f }, Col(t.accentText), check);
        }
        y += rowHeight + rowGap;
    }
    y += em * 0.25f;
    text(label, { boxMin.x + boxPad, y }, t.muted, "Edit cells");
    y += label->FontSize + em * 0.5f;
    // The two ways to edit, said up front: the panel is off by default, so nobody has to find it in View.
    {
        const auto segment = ImVec2{ rowWidth * 0.5f, ImGui::GetFrameHeight() };
        draw->AddRectFilled({ boxMin.x + boxPad, y }, { boxMin.x + boxPad + rowWidth, y + segment.y }, Col(t.raised), em * 0.5f);
        struct Choice
        {
            const char* label;
            const char* tooltip;
            bool panel;
        };
        static constexpr Choice kChoices[] = {
            { "In the grid", "Like a database tool: double-click, Enter or type on a cell; types and flags have a list under the cell's arrow.", false },
            { "+ edit panel", "Also a panel on the right with every field of the current row, grouped, flags as chips. View > Edit panel (Ctrl+E) switches it later.", true },
        };
        for (int k = 0; k < 2; ++k)
        {
            const auto& choice = kChoices[k];
            const ImVec2 min{ boxMin.x + boxPad + segment.x * static_cast<float>(k), y };
            ImGui::SetCursorScreenPos(min);
            ImGui::PushID(k);
            if (ImGui::InvisibleButton("##edit", segment))
                ShowEditPanel(choice.panel);
            ImGui::PopID();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", choice.tooltip);
            const auto on = settings_.editPanel == choice.panel;
            if (on)
                draw->AddRectFilled({ min.x + 3, min.y + 3 }, { min.x + segment.x - 3, min.y + segment.y - 3 }, Col(t.panel), em * 0.375f);
            auto* const font = on ? bold : body;
            const auto size = font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, choice.label);
            text(font, { std::floor(min.x + (segment.x - size.x) * 0.5f), std::floor(min.y + (segment.y - size.y) * 0.5f) }, on ? t.text : t.muted,
                choice.label);
        }
    }
    ImGui::SetCursorScreenPos({ left, std::max(bottom, boxMin.y + boxHeight) });
    ImGui::Dummy({ 0, 0 });
    ImGui::EndChild();
}

void App::ShowNewWorkspace()
{
    // Built-in profiles and the custom ones found from the open folder (or the current one).
    auto search = search_;
    if (!schema_)
    {
        std::error_code ec;
        const auto cwd = std::filesystem::current_path(ec);
        search = app::ResolveWorkspace(cwd, cwd, std::nullopt, std::nullopt).search;
    }
    NewForm form;
    for (auto& listing : app::ListProfiles(search))
        if (!listing.shadowed)
            form.profiles.push_back(std::move(listing));
    const auto current = schema_ ? profile_.id.name : std::string(app::kDefaultProfile);
    for (std::size_t i = 0; i < form.profiles.size(); ++i)
        if (form.profiles[i].id.name == current)
            form.profile = i;
    if (!folder_.empty())
    {
        const auto suggested = PathToUtf8(folder_.parent_path() / L"new-workspace");
        strncpy_s(form.folder, suggested.c_str(), _TRUNCATE);
    }
    new_ = std::move(form);
    modal_ = "New workspace";
}

void App::DrawNewWorkspace()
{
    if (!ImGui::BeginPopupModal("New workspace", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    const auto font = ImGui::GetFontSize();
    const ImVec2 button(font * 8, 0);
    if (new_.profiles.empty())
    {
        ImGui::TextUnformatted("No profile found.");
        if (ImGui::Button("Close", button) || ImGui::IsKeyPressed(ImGuiKey_Escape))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    // The protos of the picked profile, read once per pick.
    if (new_.protosOf != new_.profile)
    {
        new_.protosOf = new_.profile;
        new_.protos.clear();
        const auto& listing = new_.profiles[new_.profile];
        Guard([&] {
            const auto schema = app::LoadProfileSchema(listing.id.builtin ? "builtin:" + listing.id.name : PathToUtf8(listing.id.file), {});
            for (const auto& proto : schema.Protos())
                new_.protos.push_back({ proto.name, proto.txtFile + (proto.locale != kNoColumn ? ", " + proto.namesFile : std::string()), true });
        });
    }

    ImGui::TextUnformatted("Folder");
    ImGui::SetNextItemWidth(font * 30);
    ImGui::InputTextWithHint("##newfolder", "a new or empty folder", new_.folder, sizeof new_.folder);
    ImGui::SameLine();
    if (ImGui::Button("Browse..."))
        if (const auto picked = PickFolder(window_, L"Pick the folder for the new workspace"))
            strncpy_s(new_.folder, PathToUtf8(*picked).c_str(), _TRUNCATE);

    ImGui::TextUnformatted("Profile");
    ImGui::SetNextItemWidth(font * 30);
    const auto& picked = new_.profiles[new_.profile];
    if (ImGui::BeginCombo("##newprofile", app::ProfileDisplayName(picked).c_str()))
    {
        for (std::size_t i = 0; i < new_.profiles.size(); ++i)
        {
            const auto& listing = new_.profiles[i];
            if (ImGui::Selectable(app::ProfileDisplayName(listing).c_str(), i == new_.profile))
                new_.profile = i;
            if (!listing.structs.empty())
            {
                ImGui::SameLine(font * 14);
                ImGui::TextDisabled("%s", listing.structs.c_str());
            }
        }
        ImGui::EndCombo();
    }
    ImGui::PushTextWrapPos(font * 36);
    if (!new_.profiles[new_.profile].description.empty())
        ImGui::TextDisabled("%s", new_.profiles[new_.profile].description.c_str());
    ImGui::PopTextWrapPos();

    ImGui::TextUnformatted("Files");
    auto any = false;
    for (auto& proto : new_.protos)
    {
        ImGui::Checkbox(proto.files.c_str(), &proto.write);
        any = any || proto.write;
    }
    ImGui::Spacing();
    ImGui::PushTextWrapPos(font * 36);
    ImGui::TextDisabled("Each file gets just its header, and eterproto.json names the profile. Add rows with Edit > New row (Insert), "
                        "then Tools > Pack writes the client files and Tools > Export SQL the SQL.");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    const auto ready = any && new_.folder[0] != '\0';
    ImGui::BeginDisabled(!ready);
    if (ImGui::Button("Create", button) || (ready && ImGui::IsKeyPressed(ImGuiKey_Enter)))
    {
        ImGui::CloseCurrentPopup();
        Guard([&] { CreateNewWorkspace(); });
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", button) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::CreateNewWorkspace()
{
    const auto dir = app::PathFromUtf8(new_.folder);
    if (!dir.is_absolute())
        throw std::runtime_error("Pick the folder for the new workspace with Browse..., or type its full path.");
    const auto& listing = new_.profiles.at(new_.profile);
    // How the folder's eterproto.json names the profile: its name when that finds the same profile from there.
    const auto search = app::ResolveWorkspace(dir, dir, std::nullopt, std::nullopt).search;
    const auto ref = app::ProfileReference(listing.id, search, dir);
    const auto schema = app::LoadProfileSchema(ref, search);
    std::vector<const Proto*> protos;
    for (const auto& choice : new_.protos)
        if (choice.write)
            if (const auto* const proto = schema.FindProto(choice.name))
                protos.push_back(proto);
    const auto written = app::CreateWorkspace(dir, protos, ref);
    if (!OpenFolder(dir))
        return;
    saveMessage_ = "created " + std::to_string(written.size()) + " files in " + PathToUtf8(dir) + "; add rows with Edit > New row (Insert)";
}

bool App::IsBaseCountry(std::string_view country) const
{
    if (country == countriesBase_)
        return true;
    const auto* const locale = app::FindLocale(country);
    return locale && locale == app::FindLocale(countriesBase_);
}

void App::DrawCountryPicker()
{
    const auto font = ImGui::GetFontSize();
    const auto flag = FlagSize();
    ImGui::TextDisabled("Country");
    ImGui::SetNextItemWidth(font * 5.0f);
    // The list is wider than the box: flag, code, language, code page and how many names the country has.
    ImGui::SetNextWindowSizeConstraints({ font * 26.0f, 0.0f }, { FLT_MAX, FLT_MAX });
    if (ImGui::BeginCombo("##country", nullptr, ImGuiComboFlags_HeightLarge | ImGuiComboFlags_CustomPreview))
    {
        // Names the active tab has per country (a line of its own in <country>\<names file>).
        const auto* const tab = ActiveTab();
        const auto total = tab ? tab->Table().Size() : 0;
        const auto translated = [&](const std::string& country) -> std::optional<std::size_t> {
            if (!tab)
                return std::nullopt;
            const auto& codes = tab->source->Countries();
            const auto found = std::find(codes.begin(), codes.end(), country);
            if (found == codes.end())
                return std::nullopt;
            const auto column = tab->source->CountryColumn(static_cast<std::size_t>(found - codes.begin()));
            std::size_t own = 0;
            for (std::size_t row = 0; row < total; ++row)
                own += tab->Table().At(row)[column].extra != 0;
            return own;
        };
        auto* const draw = ImGui::GetWindowDrawList();
        const auto width = ImGui::GetContentRegionAvail().x;
        const auto text = ImGui::GetColorU32(ImGuiCol_Text);
        const auto dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
        const auto pad = ImGui::GetStyle().ItemInnerSpacing.x;
        const auto codeX = flag.x + pad * 2;
        const auto languageX = codeX + font * 3.0f;

        const auto offerRoot = HasRootNames();
        if (offerRoot && ImGui::Selectable("##root", picked_ < 0, 0, { width, 0 }))
            PickCountry(-1);
        if (offerRoot)
        {
            const auto min = ImGui::GetItemRectMin();
            const auto mid = min.y + (ImGui::GetItemRectSize().y - flag.y) * 0.5f;
            if (const auto language = RootLanguage(); !language.empty())
                DrawFlag(draw, { min.x, mid }, flag, language);
            else
                draw->AddRect({ min.x, mid }, { min.x + flag.x, mid + flag.y }, dim);
            draw->AddText({ min.x + codeX, min.y }, text, "(root)");
            const auto rootText = !tab ? std::string("the fallback")
                : tab->source->HasRootNames() ? tab->proto->namesFile + ", the fallback"
                                              : "no " + tab->proto->namesFile + ": shows NAME (what a pack writes)";
            draw->AddText({ min.x + languageX + font * 1.0f, min.y }, dim, rootText.c_str());
            ImGui::Separator();
        }

        // The base language first, then the others as they are.
        std::vector<std::size_t> order;
        for (std::size_t i = 0; i < countries_.size(); ++i)
            if (IsBaseCountry(countries_[i]))
                order.insert(order.begin(), i);
            else
                order.push_back(i);
        for (const auto i : order)
        {
            const auto& country = countries_[i];
            const auto* const locale = app::FindLocale(country);
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable("##country", picked_ == static_cast<int>(i), 0, { width, 0 }))
                PickCountry(static_cast<int>(i));
            const auto hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            const auto min = ImGui::GetItemRectMin();
            const auto max = ImGui::GetItemRectMax();
            DrawFlag(draw, { min.x, min.y + (max.y - min.y - flag.y) * 0.5f }, flag, country);
            const std::string code(locale ? locale->code : std::string_view(country));
            draw->AddText({ min.x + codeX, min.y }, text, code.c_str());
            std::string language = locale ? std::string(locale->language) : std::string("Unknown code");
            std::string detail = " \xC2\xB7 " + std::to_string(app::CountryCodepage(country, codepages_.locale)) + (locale ? "" : " (workspace)");
            if (locale && country != locale->code)
                detail += " \xC2\xB7 folder " + country;   // a full name (hongkong): the short code above, the folder here
            draw->AddText({ min.x + languageX, min.y }, text, language.c_str());
            draw->AddText({ min.x + languageX + ImGui::CalcTextSize(language.c_str()).x, min.y }, dim, detail.c_str());
            auto right = max.x - pad * 2;   // clear of the popup's edge
            if (const auto own = translated(country))
            {
                const auto count = std::to_string(*own) + " / " + std::to_string(total);
                const auto size = ImGui::CalcTextSize(count.c_str());
                right -= size.x;
                // none yet: red; under 95 %: amber
                const auto colour = *own == 0 && total > 0 ? Col(CurrentTheme().issue)
                    : total > 0 && *own * 100 < total * 95 ? Col(CurrentTheme().warn) : dim;
                draw->AddText({ right, min.y }, colour, count.c_str());
            }
            if (IsBaseCountry(country))
            {
                const auto size = ImGui::CalcTextSize("base");
                const ImVec2 badgeMax{ right - pad * 2, max.y - 1 };
                const ImVec2 badgeMin{ badgeMax.x - size.x - pad * 2, min.y + 1 };
                draw->AddRectFilled(badgeMin, badgeMax, ImGui::GetColorU32(ImGuiCol_Header), (badgeMax.y - badgeMin.y) * 0.5f);
                draw->AddText({ badgeMin.x + pad, min.y }, text, "base");
            }
            if (hovered)
                ImGui::SetTooltip("%s", locale ? (country + " = " + std::string(locale->code) + ", " + std::string(locale->language) + ", code page "
                    + std::to_string(locale->codepage) + (IsBaseCountry(country) ? "\nthe default language (\"countries_base\")" : "")).c_str()
                    : (country + ": not in the locale table; code page " + std::to_string(codepages_.locale) + " from the workspace").c_str());
        }
        ImGui::Separator();
        if (ImGui::Selectable("+ Add language...", false, 0, { width, 0 }))
            OpenAddLanguage();
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Whose names LOCALE_NAME shows and edits: (root) is %s, a country is <country>\\%s.\nGreyed names come from the root names (or the Korean name).",
            tabs_.front().proto->namesFile.c_str(), tabs_.front().proto->namesFile.c_str());
    if (ImGui::BeginComboPreview())
    {
        if (picked_ < 0)
        {
            const auto pos = ImGui::GetCursorScreenPos();
            if (const auto language = RootLanguage(); !language.empty())
            {
                DrawFlag(ImGui::GetWindowDrawList(), { pos.x, pos.y + (ImGui::GetTextLineHeight() - flag.y) * 0.5f }, flag, language);
                ImGui::SetCursorScreenPos({ pos.x + flag.x + ImGui::GetStyle().ItemInnerSpacing.x, pos.y });
            }
            ImGui::TextUnformatted("(root)");
        }
        else
        {
            const auto& country = countries_[static_cast<std::size_t>(picked_)];
            const auto* const locale = app::FindLocale(country);
            const auto pos = ImGui::GetCursorScreenPos();
            DrawFlag(ImGui::GetWindowDrawList(), { pos.x, pos.y + (ImGui::GetTextLineHeight() - flag.y) * 0.5f }, flag, country);
            ImGui::SetCursorScreenPos({ pos.x + flag.x + ImGui::GetStyle().ItemInnerSpacing.x, pos.y });
            ImGui::TextUnformatted(locale ? std::string(locale->code).c_str() : country.c_str());
        }
        ImGui::EndComboPreview();
    }
}

bool App::HasRootNames() const
{
    return std::any_of(tabs_.begin(), tabs_.end(), [](const ProtoTab& tab) { return tab.source && tab.source->HasRootNames(); });
}

std::string App::RootLanguage() const
{
    if (countries_.empty())
        return {};
    for (const auto& country : countries_)
        if (IsBaseCountry(country))
            return {};
    return countriesBase_;
}

void App::OpenAddLanguage()
{
    addSearch_[0] = 0;
    addOther_[0] = 0;
    addPick_.clear();
    modal_ = "Add language";
}

void App::DrawAddLanguage()
{
    if (!ImGui::BeginPopupModal("Add language", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    const auto font = ImGui::GetFontSize();
    const auto flag = FlagSize();
    const auto lower = [](std::string text) {
        for (auto& c : text)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        return text;
    };
    const auto present = [&](const app::LocaleInfo& locale) {
        return std::any_of(countries_.begin(), countries_.end(), [&](const std::string& country) { return app::FindLocale(country) == &locale; });
    };
    const auto search = lower(addSearch_);
    const auto matches = [&](const app::LocaleInfo& locale) {
        if (search.empty())
            return true;
        if (std::string(locale.code).find(search) != std::string::npos || lower(std::string(locale.language)).find(search) != std::string::npos)
            return true;
        for (const auto& name : locale.Names())
            if (std::string(name).find(search) != std::string::npos)
                return true;
        return false;
    };

    ImGui::TextDisabled("Search a language, a code or a full name (fr, france, hk, hongkong)");
    ImGui::SetNextItemWidth(font * 30.0f);
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere();
    ImGui::InputText("##search", addSearch_, sizeof(addSearch_));

    // A grid of buttons: flag, code, language; the picked one stays selected.
    const ImVec2 cell(font * 10.0f, ImGui::GetFrameHeight() * 1.2f);
    const auto grid = [&](bool main) {
        auto column = 0;
        auto shown = 0;
        for (const auto& locale : app::Locales())
        {
            if (locale.main != main || present(locale) || !matches(locale))
                continue;
            if (column > 0)
                ImGui::SameLine();
            ImGui::PushID(locale.code.data());
            const std::string code(locale.code);
            if (ImGui::Selectable("##locale", addPick_ == code, ImGuiSelectableFlags_NoAutoClosePopups, cell))
            {
                addPick_ = code;
                addOther_[0] = 0;
            }
            ImGui::PopID();
            const auto min = ImGui::GetItemRectMin();
            auto* const draw = ImGui::GetWindowDrawList();
            const auto y = min.y + (cell.y - ImGui::GetTextLineHeight()) * 0.5f;
            DrawFlag(draw, { min.x + 4, min.y + (cell.y - flag.y) * 0.5f }, flag, code);
            draw->AddText({ min.x + 8 + flag.x, y }, ImGui::GetColorU32(ImGuiCol_Text), code.c_str());
            draw->AddText({ min.x + 8 + flag.x + font * 1.6f, y }, ImGui::GetColorU32(ImGuiCol_TextDisabled), std::string(locale.language).c_str());
            column = (column + 1) % 3;
            ++shown;
        }
        if (shown == 0)
            ImGui::TextDisabled(main ? "(every main language is in the workspace, or none matches)" : "(none matches)");
    };
    grid(true);
    auto more = 0;
    for (const auto& locale : app::Locales())
        more += !locale.main && !present(locale) && matches(locale);
    // Collapsed unless the search narrowed it down.
    ImGui::SetNextItemOpen(!search.empty(), ImGuiCond_Always);
    if (ImGui::CollapsingHeader(("More languages (" + std::to_string(more) + ")###more").c_str()))
        grid(false);

    ImGui::TextDisabled("Or a folder name of your own:");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(font * 10.0f);
    if (ImGui::InputText("##other", addOther_, sizeof(addOther_)))
        addPick_ = lower(addOther_);

    ImGui::Separator();
    const auto* const locale = addPick_.empty() ? nullptr : app::FindLocale(addPick_);
    std::string names;
    for (const auto& tab : tabs_)
        names += (names.empty() ? "" : " and ") + addPick_ + "\\" + tab.proto->CountryNames();
    if (addPick_.empty())
        ImGui::TextDisabled("Pick a language.");
    else
    {
        ImGui::PushTextWrapPos(font * 34.0f);
        ImGui::Text("Adds %s (%s): creates %s with only the header; every name falls back to the root names until it is translated. Code page %u.",
            locale ? std::string(locale->language).c_str() : "an unknown code", addPick_.c_str(), names.c_str(),
            app::CountryCodepage(addPick_, codepages_.locale));
        ImGui::PopTextWrapPos();
    }
    const ImVec2 button(font * 8, 0);
    ImGui::BeginDisabled(addPick_.empty());
    if (ImGui::Button("Add", button))
    {
        ImGui::CloseCurrentPopup();
        Guard([&] {
            std::vector<const Proto*> protos;
            for (const auto& tab : tabs_)
                protos.push_back(tab.proto);
            const auto added = app::AddCountry(folder_, addPick_, protos);
            // Reopen on the new country.
            settings_.recentCountries[PathToUtf8(folder_)] = added.folder;
            Request(After::Reload);
            saveMessage_ = "added " + added.folder + " (" + std::to_string(added.written.size()) + " names files"
                + (added.listed ? ", listed in eterproto.json" : "") + ")";
        });
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", button) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::DrawProfileAndCodepage()
{
    struct CodepageChoice
    {
        unsigned codepage;
        bool foldRomanian;
        const char* preview;
        const char* label;
    };
    static constexpr CodepageChoice kCodepages[] = { { 949, false, "949", "949 (Korean)" }, { 1250, false, "1250", "1250 (cz hu pl)" },
        { 1250, true, "1250 ro", "1250 ro (writes \xC8\x99 \xC8\x9B as \xC5\x9F \xC5\xA3)" }, { 1251, false, "1251", "1251 (ru)" },
        { 1252, false, "1252", "1252 (de dk en es fr it nl pt)" }, { 1253, false, "1253", "1253 (gr)" }, { 1254, false, "1254", "1254 (tr)" },
        { 1256, false, "1256", "1256 (ae)" }, { 65001, false, "65001", "65001 (UTF-8)" } };

    const auto font = ImGui::GetFontSize();
    const auto spacing = ImGui::GetStyle().ItemSpacing.x;
    const char* const profileLabel = "Profile";
    const char* const codepageLabel = "LOCALE_NAME code page";
    const auto profileWidth = font * 11.0f;
    const auto codepageWidth = font * 5.5f;
    const char* const countryLabel = "Country";
    const auto countryWidth = countries_.empty() ? 0.0f : ImGui::CalcTextSize(countryLabel).x + font * 5.0f + spacing * 4;
    ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(profileLabel).x - profileWidth - ImGui::CalcTextSize(codepageLabel).x - codepageWidth
        - spacing * 6 - font * 1.5f - countryWidth);

    if (!countries_.empty())
    {
        DrawCountryPicker();
        ImGui::SameLine();
        auto all = allCountries_;
        if (ImGui::Checkbox("All", &all))
            ShowAllCountries(all);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Every country as a column of its own, next to the root names (View > All countries)");
        ImGui::SameLine(0, spacing * 3);
    }

    ImGui::TextDisabled("%s", profileLabel);
    ImGui::SetNextItemWidth(profileWidth);
    // Each profile with the sizes of the structs it writes in a second column ("item r207, mob r292").
    auto nameWidth = 0.0f;
    auto structsWidth = 0.0f;
    for (const auto& listing : profiles_)
        if (!listing.shadowed)
        {
            nameWidth = std::max(nameWidth, ImGui::CalcTextSize(app::ProfileDisplayName(listing).c_str()).x);
            structsWidth = std::max(structsWidth, ImGui::CalcTextSize(listing.structs.c_str()).x);
        }
    ImGui::SetNextWindowSizeConstraints(ImVec2(std::max(font * 16, nameWidth + structsWidth + font * 3), 0), ImVec2(FLT_MAX, FLT_MAX));
    if (ImGui::BeginCombo("##profile", profile_.id.name.c_str()))
    {
        for (const auto& listing : std::vector<app::ProfileListing>(profiles_))
        {
            if (listing.shadowed)
                continue;
            const auto current = listing.id.builtin == profile_.id.builtin && listing.id.name == profile_.id.name;
            const auto x = ImGui::GetCursorPosX();
            if (ImGui::Selectable(app::ProfileDisplayName(listing).c_str(), current) && !current)
                Guard([&] { RequestProfile(listing); });
            const auto hovered = ImGui::IsItemHovered();
            if (!listing.structs.empty())
            {
                ImGui::SameLine(x + nameWidth + font * 1.5f);
                ImGui::TextDisabled("%s", listing.structs.c_str());
            }
            if (hovered && !listing.description.empty())
                ImGui::SetTooltip("%s\n%s", listing.description.c_str(), listing.id.builtin ? "built-in" : PathToUtf8(listing.id.file).c_str());
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The proto structures this folder uses. Picking another one writes \"schema\" into\n%s and reloads.",
            PathToUtf8(folder_ / L"eterproto.json").c_str());

    ImGui::SameLine(0, spacing * 3);
    ImGui::TextDisabled("%s", codepageLabel);
    ImGui::SetNextItemWidth(codepageWidth);
    const char* preview = "";
    for (const auto& choice : kCodepages)
        if (choice.codepage == codepages_.locale && choice.foldRomanian == codepages_.foldRomanian)
            preview = choice.preview;
    ImGui::SetNextWindowSizeConstraints(ImVec2(font * 15, 0), ImVec2(FLT_MAX, FLT_MAX));
    if (ImGui::BeginCombo("##codepage", *preview ? preview : std::to_string(codepages_.locale).c_str()))
    {
        for (const auto& choice : kCodepages)
        {
            if (ImGui::Selectable(choice.label, codepages_.locale == choice.codepage && codepages_.foldRomanian == choice.foldRomanian))
            {
                codepages_.locale = choice.codepage;
                if (!settings_.koreanNames)
                    codepages_.text = choice.codepage;
                codepages_.foldRomanian = choice.foldRomanian;
                for (auto& tab : tabs_)
                    tab.filterDirty = true;
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("How LOCALE_NAME bytes are shown and written, for this session.\nThe default comes from \"codepage\" in eterproto.json (a number or a country: de, ro, ...).");
}

void App::DrawHeader()
{
    const auto& t = CurrentTheme();
    const auto em = ImGui::GetFontSize();
    auto* const draw = ImGui::GetWindowDrawList();
    auto* const label = SmallFont();
    auto* const bold = BoldFont();
    auto* const body = ImGui::GetFont();
    const auto height = em * 3.25f;
    const auto start = ImGui::GetCursorScreenPos();
    const auto width = ImGui::GetContentRegionAvail().x;
    const auto midY = start.y + height * 0.5f;
    const auto textWidth = [](ImFont* font, const std::string& s) { return font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, s.c_str()).x; };

    // The workspace: the folder's name, its path on hover.
    auto where = folder_.empty() ? tabs_.front().source->TextFile().parent_path() : folder_;
    auto name = PathToUtf8(where.filename());
    if (name.empty())
        name = PathToUtf8(where);
    auto* const nameFont = FontHasGlyphs(bold, name) ? bold : body;
    const std::string caption = countries_.empty() ? "WORKSPACE" : "WORKSPACE \xC2\xB7 COUNTRIES";
    const auto blockWidth = std::min(std::max(textWidth(label, caption), textWidth(nameFont, name)), em * 14);
    const auto blockTop = midY - (label->FontSize + nameFont->FontSize + 2) * 0.5f;
    auto x = start.x + em * 0.25f;
    ImGui::SetCursorScreenPos({ x, blockTop });
    ImGui::InvisibleButton("##workspace", { blockWidth, label->FontSize + nameFont->FontSize + 2 });
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", PathToUtf8(where).c_str());
    draw->AddText(label, label->FontSize, { x, blockTop }, Col(t.muted), caption.c_str());
    draw->PushClipRect({ x, blockTop }, { x + blockWidth, blockTop + height }, true);
    draw->AddText(nameFont, nameFont->FontSize, { x, blockTop + label->FontSize + 2 }, Col(t.text), name.c_str());
    draw->PopClipRect();
    x += blockWidth + em * 1.1f;
    draw->AddLine({ x, midY - em * 0.9f }, { x, midY + em * 0.9f }, Col(t.line));
    x += em * 1.1f;

    // The protos as a segmented control, each with its row count.
    const auto pad = 4.0f;
    const auto segmentHeight = ImGui::GetFrameHeight();
    const auto boxTop = midY - segmentHeight * 0.5f - pad;
    auto segmentsWidth = pad;
    std::vector<float> widths;
    for (auto& tab : tabs_)
    {
        const auto count = std::to_string(tab.view.size());
        widths.push_back(em * 1.5f + textWidth(bold, tab.proto->name + "_proto") + em * 0.5f + textWidth(label, count) + em);
        segmentsWidth += widths.back() + pad;
    }
    draw->AddRectFilled({ x, boxTop }, { x + segmentsWidth, boxTop + segmentHeight + pad * 2 }, Col(t.raised), em * 0.625f);
    auto sx = x + pad;
    for (std::size_t i = 0; i < tabs_.size(); ++i)
    {
        auto& tab = tabs_[i];
        const ImVec2 min{ sx, boxTop + pad };
        const ImVec2 max{ sx + widths[i], min.y + segmentHeight };
        ImGui::SetCursorScreenPos(min);
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::InvisibleButton("##proto", { widths[i], segmentHeight }))
            active_ = i;
        ImGui::PopID();
        const auto on = active_ == i;
        if (on)
            draw->AddRectFilled(min, max, Col(t.panel), em * 0.45f);
        else if (ImGui::IsItemHovered())
            draw->AddRectFilled(min, max, Col(t.panel, 0.5f), em * 0.45f);
        const auto title = tab.proto->name + "_proto";
        auto* const font = on ? bold : body;
        const auto textY = min.y + (segmentHeight - font->FontSize) * 0.5f;
        draw->AddText(font, font->FontSize, { min.x + em * 0.75f, textY }, Col(on ? t.text : t.muted), title.c_str());
        const auto count = std::to_string(tab.view.size());
        const auto badgeX = min.x + em * 0.75f + textWidth(bold, title) + em * 0.5f;
        const auto badgeWidth = textWidth(label, count) + em * 0.875f;
        const ImVec2 badgeMin{ badgeX, min.y + (segmentHeight - label->FontSize) * 0.5f - em * 0.15f };
        draw->AddRectFilled(badgeMin, { badgeMin.x + badgeWidth, badgeMin.y + label->FontSize + em * 0.3f }, on ? Col(t.accent, 0.16f) : Col(t.line), em);
        draw->AddText(label, label->FontSize, { badgeMin.x + em * 0.4375f, badgeMin.y + em * 0.15f }, Col(on ? t.accentText : t.muted), count.c_str());
        sx += widths[i] + pad;
    }

    // Unsaved edits and Save on the right.
    // A packed file opened (or a profile converted) has txt still to write though no cell changed: Save writes it too.
    std::size_t dirty = 0;
    auto pending = false;
    for (auto& tab : tabs_)
    {
        dirty += DirtyCount(tab);
        pending = pending || tab.source->PendingWrite();
    }
    const auto unsaved = dirty > 0 || pending;
    const char* const saveLabel = "Save";
    const auto* const glyph = IconGlyph(Icon::Save);
    const auto glyphWidth = ImGui::CalcTextSize(glyph).x;
    const auto saveWidth = em * 1.5f + glyphWidth + em * 0.4f + textWidth(bold, saveLabel);
    const auto saveHeight = ImGui::GetFrameHeight() + 4;
    // Never over the proto switch in a narrow window: past the right edge instead.
    const ImVec2 saveMin{ std::max(start.x + width - saveWidth - em * 0.25f, sx + em), midY - saveHeight * 0.5f };
    ImGui::SetCursorScreenPos(saveMin);
    // Not gated on the counts: a cell still being typed in commits at the end of the frame, then saves.
    if (ImGui::InvisibleButton("##save", { saveWidth, saveHeight }))
    {
        ImGui::ClearActiveID();
        saveAfterFrame_ = std::vector<std::size_t>{};
        for (std::size_t i = 0; i < tabs_.size(); ++i)
            saveAfterFrame_->push_back(i);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Save every changed file (Ctrl+Shift+S; Ctrl+S saves the open tab)");
    const auto hovered = ImGui::IsItemHovered();
    const ImVec2 saveMax{ saveMin.x + saveWidth, saveMin.y + saveHeight };
    draw->AddRectFilled(saveMin, saveMax, unsaved ? Col(t.accent) : Col(t.raised), em * 0.5f);
    if (hovered)
        draw->AddRectFilled(saveMin, saveMax, unsaved ? Col(0xffffff, 0.08f) : Col(t.accent, 0.14f), em * 0.5f);
    const auto ink = unsaved ? t.onAccent : t.muted;
    draw->AddText({ saveMin.x + em * 0.75f, saveMin.y + (saveHeight - em) * 0.5f }, Col(ink), glyph);
    draw->AddText(bold, bold->FontSize, { saveMin.x + em * 0.75f + glyphWidth + em * 0.4f, saveMin.y + (saveHeight - bold->FontSize) * 0.5f }, Col(ink),
        saveLabel);
    const auto note = dirty ? std::to_string(dirty) + (dirty == 1 ? " unsaved edit" : " unsaved edits")
                            : pending ? std::string("txt not written yet") : std::string("no unsaved edits");
    const auto noteX = saveMin.x - em - textWidth(body, note);
    if (noteX > sx + em)
    {
        draw->AddText({ noteX, midY - body->FontSize * 0.5f }, Col(t.muted), note.c_str());
        draw->AddCircleFilled({ noteX - em * 0.6f, midY }, em * 0.22f, Col(unsaved ? t.warn : t.ok));
    }

    const auto padX = ImGui::GetStyle().WindowPadding.x;
    draw->AddLine({ start.x - padX, start.y + height }, { start.x + width + padX, start.y + height }, Col(t.line));
    ImGui::SetCursorScreenPos({ start.x, start.y + height });
    ImGui::Dummy({ 0, 0 });
}

void App::DrawStatus()
{
    if (tabs_.empty())
    {
        if (!saveMessage_.empty())
            ImGui::TextColored(Rgb(CurrentTheme().ok), "%s", saveMessage_.c_str());
        return;
    }
    const auto& t = CurrentTheme();
    // A coloured dot before a status: green when fine, the warning or issue colour otherwise.
    const auto dot = [&](unsigned colour) {
        const auto at = ImGui::GetCursorScreenPos();
        const auto line = ImGui::GetTextLineHeight();
        ImGui::GetWindowDrawList()->AddCircleFilled({ at.x + line * 0.25f, at.y + line * 0.5f }, line * 0.2f, Col(colour));
        ImGui::Dummy({ line * 0.5f, line });
        ImGui::SameLine(0, line * 0.35f);
    };
    const auto* const tab = ActiveTab();
    std::string files;
    for (const auto& each : tabs_)
        files += (files.empty() ? "" : ", ") + PathToUtf8(each.source->TextFile().filename());
    ImGui::TextUnformatted((files + " loaded").c_str());
    if (!tab)
        return;
    ImGui::SameLine(0, 30);
    const auto dirty = DirtyCount(*const_cast<ProtoTab*>(tab));
    dot(dirty ? t.warn : t.ok);
    if (dirty)
        ImGui::TextColored(Rgb(t.warn), "%zu cells changed (unsaved)", dirty);
    else
        ImGui::TextDisabled("no unsaved changes");
    std::size_t errors = 0;
    std::size_t warnings = 0;
    for (const auto& issue : tab->issues)
        ++(issue.warning ? warnings : errors);
    ImGui::SameLine(0, 30);
    dot(errors ? t.issue : warnings ? t.warn : t.ok);
    const auto label = "check: " + std::to_string(errors) + " errors, " + std::to_string(warnings) + " warnings";
    if (errors)
        ImGui::PushStyleColor(ImGuiCol_Text, IssueTextColour());
    if (ImGui::Selectable(label.c_str(), showIssues, ImGuiSelectableFlags_None, ImGui::CalcTextSize(label.c_str())))
        showIssues = !showIssues;
    if (errors)
        ImGui::PopStyleColor();
    ImGui::SameLine(0, 30);
    ImGui::Text("%zu / %zu rows", tab->view.size(), tab->Table().LiveCount());
    ImGui::SameLine(0, 30);
    ImGui::Text("undo: %zu", tab->Table().UndoDepth());
    if (!saveMessage_.empty())
    {
        ImGui::SameLine(0, 30);
        ImGui::TextColored(Rgb(t.ok), "%s", saveMessage_.c_str());
    }
}

void App::DrawModals()
{
    if (openError_)
    {
        ImGui::OpenPopup("Error");
        openError_ = false;
    }
    if (!modal_.empty())
    {
        ImGui::OpenPopup(modal_.c_str());
        modal_.clear();
    }
    const auto text = [&] {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 45);
        ImGui::TextUnformatted(modalText_.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
    };
    const ImVec2 button(ImGui::GetFontSize() * 8, 0);
    DrawAddLanguage();
    DrawDuplicateRows();
    DrawDeleteRows();
    DrawClientLocale();
    if (ImGui::BeginPopupModal("About EterProto ReMIX", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        const std::string version = std::string("EterProto ReMIX GUI ") + ETERPROTO_VERSION + (sizeof(void*) == 8 ? " (x64)" : " (x86)");
        ImGui::TextUnformatted(version.c_str());
        ImGui::TextDisabled("item_proto / mob_proto: txt files, client binaries and SQL");
        ImGui::Spacing();
        ImGui::Text("by %s", ETERPROTO_AUTHOR);
        ImGui::TextLinkOpenURL(ETERPROTO_URL);
        ImGui::Spacing();
        ImGui::TextDisabled("%s. MIT licence; the libraries it links are listed in THIRD-PARTY-NOTICES.txt next to the exe.", ETERPROTO_COPYRIGHT);
        ImGui::Spacing();
        // For bug reports: the exact build in one paste.
        if (ImGui::Button("Copy version", button))
            ImGui::SetClipboardText(version.c_str());
        ImGui::SameLine();
        if (ImGui::Button("Close", button) || ImGui::IsKeyPressed(ImGuiKey_Escape))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        std::string list;
        for (auto& tab : tabs_)
            if (const auto count = DirtyCount(tab))
                list += PathToUtf8(tab.source->TextFile().filename()) + ": " + std::to_string(count) + " changes\n";
        ImGui::TextUnformatted(("Unsaved changes:\n" + list).c_str());
        if (ImGui::Button("Save", button))
        {
            ImGui::CloseCurrentPopup();
            std::vector<std::size_t> all;
            for (std::size_t i = 0; i < tabs_.size(); ++i)
                all.push_back(i);
            Guard([&] { RequestSave(all, false); });
        }
        ImGui::SameLine();
        if (ImGui::Button("Discard", button))
        {
            ImGui::CloseCurrentPopup();
            Guard([&] { Continue(); });
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", button) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            after_ = After::None;
            g_drops.clear();   // the rest of a drop that was waiting for this answer
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Save anyway?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        text();
        if (ImGui::Button("Save anyway", button))
        {
            ImGui::CloseCurrentPopup();
            Guard([&] { RunSaves(); });
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", button) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            saveQueue_.clear();
            after_ = After::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Changed on disk", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        text();
        if (ImGui::Button("Overwrite", button))
        {
            ImGui::CloseCurrentPopup();
            saveOptions_.force = true;
            Guard([&] { RunSaves(); });
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", button) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            saveQueue_.clear();
            after_ = After::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Convert txt files", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        text();
        if (ImGui::Button("Convert", button) && conversion_)
        {
            ImGui::CloseCurrentPopup();
            Guard([&] { Convert(); });
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", button) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            conversion_.reset();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Save normalized?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        text();
        if (ImGui::Button("Rewrite", button))
        {
            ImGui::CloseCurrentPopup();
            Guard([&] { RequestSave({ active_ }, true); });
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", button) || ImGui::IsKeyPressed(ImGuiKey_Escape))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Unpack client locales", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        text();
        if ((ImGui::Button("Convert", button) || ImGui::IsKeyPressed(ImGuiKey_Enter)) && import_)
        {
            ImGui::CloseCurrentPopup();
            Guard([&] { RunImport(); });
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", button) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            import_.reset();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    DrawNewWorkspace();
    for (const auto* const result : { "Pack", "Export SQL", "Pack from database" })
        if (ImGui::BeginPopupModal(result, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            text();
            if (ImGui::Button("OK", button) || ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    if (ImGui::BeginPopupModal("Pack all countries", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        text();
        if (ImGui::Button("OK", button) || ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_Escape))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowSizeConstraints({ 360, 0 }, { 900, 700 });
    if (ImGui::BeginPopupModal("Error", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 45);
        ImGui::TextUnformatted(error_.c_str());
        ImGui::PopTextWrapPos();
        if (ImGui::Button("OK", { 120, 0 }) || ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            error_.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void App::Frame()
{
    const auto* const viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar
        | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin("main", nullptr, flags);
    ImGui::PopStyleVar();

    DrainDrops();
    DrawMenu();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O))
        Guard([&] { Request(After::Pick); });
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_N))
        Guard([&] { Request(After::New); });
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_P) && PlainFolder())
        Guard([&] { Request(After::Pack); });
    // Saving waits for the end of the frame so a field still being typed in commits first.
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S) && ActiveTab())
    {
        ImGui::ClearActiveID();
        saveAfterFrame_ = std::vector<std::size_t>{ active_ };
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S) && !tabs_.empty())
    {
        ImGui::ClearActiveID();
        saveAfterFrame_ = std::vector<std::size_t>{};
        for (std::size_t i = 0; i < tabs_.size(); ++i)
            saveAfterFrame_->push_back(i);
    }
    if (!tabs_.empty() && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_PageDown))
        selectTab_ = (active_ + 1) % tabs_.size();
    if (!tabs_.empty() && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_PageUp))
        selectTab_ = (active_ + tabs_.size() - 1) % tabs_.size();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_E))
        ShowEditPanel(!EditPanelShown());
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_M) && !tabs_.empty())
        showMassUpdate = !showMassUpdate;
    if (auto* const tab = ActiveTab(); tab && !ImGui::GetIO().WantTextInput)
    {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z))
            tab->Table().Undo();
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z))
            tab->Table().Redo();
        if (ImGui::IsKeyChordPressed(ImGuiKey_Insert))
            Guard([&] { NewRow(*tab); });
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D))
            Guard([&] { DuplicateRow(*tab); });
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Delete))
            Guard([&] { DeleteRows(*tab); });
    }

    const auto statusHeight = ImGui::GetFrameHeightWithSpacing();
    if (!tabs_.empty())
    {
        if (selectTab_ && *selectTab_ < tabs_.size())
            active_ = *selectTab_;
        selectTab_.reset();
        active_ = std::min(active_, tabs_.size() - 1);
        DrawHeader();
        {
            const auto i = active_;
            auto& tab = tabs_[i];
            // The IDs the tab bar used to give (imgui.ini keeps each grid's column widths under them).
            ImGui::PushID("protos");
            ImGui::PushID(("###" + tab.proto->name).c_str());
            {
                DirtyCount(tab);
                UpdateIssues(tab);
                DrawFilterBar(*this, tab);
                if (tab.filterDirty)
                    CompileFilter(tab);
                if (tab.viewVersion != tab.Table().Version())
                    RefreshView(tab);
                const auto panelWidth = EditPanelShown() ? ImGui::GetFontSize() * 30 + ImGui::GetStyle().ItemSpacing.x : 0.0f;
                // The grid moves its current cell itself: ImGui's keyboard navigation would fight it.
                // Only the table scrolls: the filter bar and the row bar stay put.
                ImGui::BeginChild("grid", { -panelWidth, -statusHeight }, ImGuiChildFlags_None,
                    ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
                DrawGrid(*this, tab);
                ImGui::EndChild();
                if (EditPanelShown())
                {
                    ImGui::SameLine();
                    ImGui::BeginChild("edit", { 0, -statusHeight }, ImGuiChildFlags_Borders);
                    DrawEditPanel(*this, tab);
                    ImGui::EndChild();
                }
            }
            ImGui::PopID();
            ImGui::PopID();
        }
    }
    else
        DrawStart();

    ImGui::Separator();
    DrawStatus();
    DrawModals();
    ImGui::End();
    if (showIssues)
        if (auto* const tab = ActiveTab())
            DrawIssues(*this, *tab, showIssues);
    if (showMassUpdate)
        massUpdate_.Draw(*this, showMassUpdate);

    FlushEditPanel(*this);
    FlushGridEdit(*this);
    if (saveAfterFrame_)
    {
        auto tabs = std::move(*saveAfterFrame_);
        saveAfterFrame_.reset();
        Guard([&] { RequestSave(std::move(tabs), false); });
    }
    if (closeFilesAfterFrame_)
    {
        closeFilesAfterFrame_ = false;
        Guard([&] { Request(After::CloseFiles); });
    }
    if (closeAfterFrame_)
    {
        closeAfterFrame_ = false;
        PostMessageW(window_, WM_CLOSE, 0, 0);
    }
    UpdateTitle();
}

}
