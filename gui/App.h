#pragma once

#include "ConditionBuilderView.h"
#include "MassUpdate.h"
#include "Settings.h"
#include "Themes.h"

#include "Codepage.h"
#include "Profiles.h"
#include "Snippets.h"
#include "Statement.h"
#include "StatementText.h"
#include "TextSource.h"

#include <eterproto/Schema.h>

#include <windows.h>

#include <cstddef>
#include <exception>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace eterproto::gui {



inline constexpr std::size_t kNever = std::numeric_limits<std::size_t>::max();

struct IssueLine
{
    std::size_t row = kNoColumn;      // table row, kNoColumn for the header or a skipped row
    std::size_t column = kNoColumn;
    std::size_t fileLine = 0;         // physical line in the txt as loaded, 0 if none
    std::string columnName;
    std::string message;
    bool warning = false;
    bool live = false;                // from an edit in this session, not from loading
};

// One key of the grid's sort; the first sorts first.
struct SortKey
{
    std::size_t column = 0;   // table column
    bool descending = false;
    bool on = true;           // the Sort panel's tick
};

struct ProtoTab
{
    const Proto* proto = nullptr;
    std::shared_ptr<const Schema> schema;   // a binary read with another profile than the session's keeps it here
    std::filesystem::path binary;           // the packed file the rows come from, empty for txt
    std::unique_ptr<app::TextSource> source;
    std::vector<std::size_t> columns;    // shown columns: txt columns and the locale name
    std::vector<std::size_t> view;       // visible rows in display order
    std::size_t current = kNoColumn;     // row shown in the edit panel
    std::size_t cell = kNoColumn;        // the grid's current cell: its table column in the current row
    std::vector<char> selected;          // per row
    std::size_t draft = kNoColumn;       // the new row being filled in (+ / Insert): shown last, marked *, until added
    std::size_t anchor = kNoColumn;      // shift-click anchor
    std::vector<SortKey> sort;           // as the headers show it: a click sorts by one column, Shift+click adds one
    bool sortOpen = false;               // the Sort panel under the Where line
    std::vector<SortKey> sortDraft;      // what the panel edits until Apply
    bool sortPending = false;            // Apply: the grid takes sortDraft into its headers on the next frame
    bool scrollToCurrent = false;
    bool followCurrent = false;          // arrow keys: scroll just enough to show the current cell

    // Filter bar
    char search[256] = {};
    char where[1024] = {};
    char vnumFrom[24] = {};
    char vnumTo[24] = {};
    char levelFrom[24] = {};
    char levelTo[24] = {};
    std::vector<std::pair<std::size_t, int>> enumFilters;   // column -> token index, -1 for all
    bool changedOnly = false;
    BuilderState builder;                 // the Where line's condition builder
    bool missingOnly = false;             // country mode: rows whose shown country name is a fallback
    std::string countrySearch;            // country mode: the search text, lower-cased, matched against the shown names
    bool filterDirty = true;
    std::optional<app::Filter> filter;    // the last condition that compiled
    std::string condition;
    std::string filterError;
    std::size_t viewVersion = kNever;

    // Caches keyed on EditTable::Version()
    std::size_t dirtyCount = 0;
    std::size_t dirtyVersion = kNever;
    std::vector<IssueLine> issues;
    std::map<std::pair<std::size_t, std::size_t>, std::string> cellIssues;
    std::size_t issuesVersion = kNever;
    std::vector<std::pair<std::string, std::vector<std::size_t>>> groups;   // edit panel groups, built on first use

    app::EditTable& Table() { return source->Table(); }
    const app::EditTable& Table() const { return source->Table(); }
};

class App
{
public:
    App(Settings& settings, HWND window);

    // Draws everything once. No exception leaves it.
    void Frame();
    // false (and an error modal) when the folder can't be opened.
    // file: open just that proto txt (opened or dropped), whatever its name.
    bool OpenFolder(const std::filesystem::path& dir, const std::filesystem::path& file = {});
    // A dropped or picked path: a folder, item_proto / mob_proto (packed), their .txt or a names file.
    void OpenPath(const std::filesystem::path& path);
    void RefreshView(ProtoTab& tab);
    std::vector<ProtoTab>& Tabs() { return tabs_; }
    app::Codepages& CurrentCodepages() { return codepages_; }
    ProtoTab* ActiveTab();

    // WM_CLOSE: true when the window may close.
    bool RequestClose();
    void ShowError(std::string message);
    // The message in the error modal, empty when none is up.
    const std::string& ErrorText() const noexcept { return error_; }

    // Runs a user action; an exception becomes an error modal.
    template <class Action>
    void Guard(Action&& action)
    {
        try
        {
            action();
        }
        catch (const std::exception& error)
        {
            ShowError(error.what());
        }
    }

    // A cell as UTF-8 text: tokens for enums/flags, decoded bytes for text.
    std::string Display(const ProtoTab& tab, std::size_t row, std::size_t column) const;
    std::size_t DirtyCount(ProtoTab& tab);
    // Load issues plus range problems of edited cells; rebuilt when the table changes.
    void UpdateIssues(ProtoTab& tab);
    void JumpTo(ProtoTab& tab, std::size_t row);
    void CompileFilter(ProtoTab& tab);
    bool showIssues = false;
    bool showMassUpdate = false;
    bool focusSearch = false;   // Edit > Find: the filter bar's Search field takes the keyboard on the next frame
    // Edit > Copy rows as ...: the selected rows (else the edited one) of the tab, in the order shown, to the clipboard.
    void CopyRows(ProtoTab& tab, app::SnippetFormat format);
    // Edit > New row (+ under the grid, Insert): a draft row with the first free vnum after the current row, shown last
    // and marked * until the check mark adds it (it then takes its place in vnum order) or the cross drops it.
    void NewRow(ProtoTab& tab);
    void CommitDraft(ProtoTab& tab);
    void CancelDraft(ProtoTab& tab);
    // Ctrl+C on the grid: the selected rows (else the current one) as tab-separated text, the shown columns in order.
    void CopyGridRows(ProtoTab& tab, const std::vector<std::size_t>& order);
    // Ctrl+V on the grid: lines with one cell per shown column are new rows (moved to the nearest free vnums when
    // theirs are taken); anything else fills the cells from the current one, right and down. One undo step.
    void PasteGrid(ProtoTab& tab, const std::vector<std::size_t>& order, std::size_t column);
    // The bar's reload: the tabs again from their files (asks about unsaved edits first).
    void ReloadFiles();
    void SetStatus(std::string message) { saveMessage_ = std::move(message); }
    // Edit > Duplicate rows: opens the dialog for the selected rows (else the current one).
    void DuplicateRow(ProtoTab& tab);
    void DrawDuplicateRows();
    void FindDuplicateTarget(ProtoTab& tab);
    // Edit > Delete rows: the selected rows (else the current one) in one undo step; the next row shown becomes current.
    void DeleteRows(ProtoTab& tab);
    // The bar's minus: asks first, naming how many rows and which vnums.
    void AskDeleteRows(ProtoTab& tab);
    void DrawDeleteRows();
    Settings& Prefs() { return settings_; }
    // The row editor on the right; hidden, the grid takes the whole width. Remembered in the GUI settings.
    bool EditPanelShown() const noexcept { return settings_.editPanel; }
    void ShowEditPanel(bool show);
    // View > Theme and the start screen's swatches: applied at once and remembered in the GUI settings.
    void UseTheme(std::string_view id);
    // Windows switched between light and dark: an auto theme follows it.
    void FollowSystemTheme();

    // Country mode: the folder's country codes (empty: a plain folder) and the one shown as LOCALE_NAME (-1: the root
    // names). Country names are table columns after the proto's own.
    const std::vector<std::string>& Countries() const noexcept { return countries_; }
    void PickCountry(int index);
    void ShowAllCountries(bool all);
    bool AllCountries() const noexcept { return allCountries_; }
    // KR: NAME (ITEM_NAME(K) in the item txt) read and written as Korean (949); off, in LOCALE_NAME's code page.
    void UseKoreanNames(bool korean);
    bool KoreanNames() const noexcept { return settings_.koreanNames; }
    // The language the root names are in when no country folder is it ("countries_base", en by default): its flag
    // marks (root) and the root's LOCALE_NAME header. Empty when that language has a folder of its own.
    std::string RootLanguage() const;
    // The schema column a table column shows (a country column shows LOCALE_NAME), and its header name.
    const Column& ColumnOf(const ProtoTab& tab, std::size_t column) const;
    std::string ColumnName(const ProtoTab& tab, std::size_t column) const;
    // A country cell without its own name: Display shows the root (or Korean) name instead.
    bool IsFallback(const ProtoTab& tab, std::size_t row, std::size_t column) const;
    // UTF-8 text as the bytes the column stores, in its code page; nullopt when the code page can't hold it.
    std::optional<std::string> EncodeCell(const ProtoTab& tab, std::size_t column, std::string_view utf8) const;
    unsigned CodepageOf(const ProtoTab& tab, std::size_t column) const;

private:
    // What to do once unsaved changes are saved or discarded.
    enum class After
    {
        None,
        Close,
        Pick,
        Open,
        Reload,
        CloseFiles,
        Profile,
        OpenText,
        OpenBinary,
        OpenBinaries,   // every packed proto of afterPath_ (a folder)
        PackCountries,
        Import,
        New,
        Pack,
        ExportSql,
        PackDatabase,
    };

    void Request(After after, std::filesystem::path path = {});
    void Continue();
    bool AnyDirty();
    void RequestSave(std::vector<std::size_t> tabs, bool normalized);
    void RunSaves();
    void DrawMenu();
    // No file open: the main actions, the recent folders and files, and where to drop files.
    void DrawStart();
    void DrawRecentMenu();
    // A recent folder or file: opened the way a drop opens it.
    void OpenRecent(const std::string& path);
    void DrawStatus();
    // Under the menu: the workspace, the proto tabs as a segmented control, unsaved edits and Save.
    void DrawHeader();
    void DrawModals();
    void PickAndOpen();
    // File > Close: back to the state at startup, nothing of the closed folder (profile, countries, a pending switch) kept.
    void CloseFiles();
    void UpdateTitle();
    // Checks that the profile fits the open txt files, then switches once unsaved edits are dealt with.
    void RequestProfile(const app::ProfileListing& listing);
    // Writes "schema" into the folder's eterproto.json and reloads; a failed reload restores the file.
    void SwitchProfile(const std::string& ref);
    // The txt files don't fit the picked profile: converts them in memory and asks before writing.
    void PrepareConversion(const std::string& ref);
    // Writes the converted files (each keeps a .bak copy), switches and reloads; a failed reload restores everything.
    void Convert();
    void DrawProfileAndCodepage();
    void DrawCountryPicker();
    bool IsBaseCountry(std::string_view country) const;
    // A root names file next to the txt (any open tab): without one, (root) holds nothing and is not offered.
    bool HasRootNames() const;
    void OpenAddLanguage();
    void DrawAddLanguage();
    // Packs every country from the files on disk (<folder>/<country>/<binary>, backups kept) and shows the result.
    void PackCountries();
    // Tools > Pack, Export SQL, Pack from database: what eterproto-cli pack / convert does for each open proto in this
    // folder, from the files on disk (or the database), then the result in a modal.
    void RunFolder(After what);
    // The open tabs are this folder's own txt files (not packed files, a country workspace or a txt under another name).
    bool PlainFolder() const;
    // File > New workspace: the form, then the folder with empty txt files of the picked profile, opened.
    void ShowNewWorkspace();
    void DrawNewWorkspace();
    void CreateNewWorkspace();
    struct NewForm
    {
        char folder[1024] = {};
        std::vector<app::ProfileListing> profiles;
        std::size_t profile = 0;
        struct ProtoChoice
        {
            std::string name;
            std::string files;   // "item_proto.txt, item_names.txt"
            bool write = true;
        };
        std::vector<ProtoChoice> protos;
        std::size_t protosOf = static_cast<std::size_t>(-1);   // the profile the list above belongs to
    };
    NewForm new_;
    ProtoTab* TabOf(const std::string& proto);
    void ShowTab(ProtoTab& tab);
    // Adds the tab, or replaces the one of the same proto (two would save to the same files), and shows it.
    void PutTab(ProtoTab tab);
    void OpenTextFile(const std::filesystem::path& path);
    // A packed proto: read with the folder's profile when it can, else the built-in that has its record size.
    void OpenBinary(const std::filesystem::path& path);
    void ApplyNames(const std::filesystem::path& path, const std::string& proto);
    // Paths dropped on the window (or by --automate) since the last frame.
    void DrainDrops();
    bool binary_ = false;   // the tabs come from packed files: Save writes txt files next to them
    // Unpack client locales: picks the client's locale folder and a destination, then shows what differs (Convert / Cancel).
    // clientDir: the client's locale (or pack) folder; empty asks for it.
    void ImportLocales(const std::filesystem::path& clientDir = {});
    // The packed protos of a folder, as when each is opened; false when it has none.
    bool OpenFolderBinaries(const std::filesystem::path& dir);
    // Open folder on a client's locale folder (country folders with packed protos, no txt): unpack it, or open one
    // country's packed files.
    struct ClientLocale
    {
        std::filesystem::path root;
        std::vector<std::string> countries;
        int pick = 0;
    };
    std::optional<ClientLocale> clientLocale_;
    void DrawClientLocale();
    // Writes the shared txt and the names (backups kept), eterproto.json when the destination has none, and opens it.
    void RunImport();
    struct Import
    {
        std::filesystem::path client;
        std::filesystem::path dest;
        std::vector<std::string> countries;
        std::string ref;           // the profile as the destination's eterproto.json names it
        bool writeConfig = false;  // the destination has no eterproto.json yet
        std::shared_ptr<Schema> schema;   // the profile the client is read with
    };
    std::optional<Import> import_;
    // The columns a tab shows: the schema's, with LOCALE_NAME swapped for the picked country, or every country after them.
    std::vector<std::size_t> ShownColumns(const ProtoTab& tab) const;
    void ApplyColumns();

    Settings& settings_;
    std::vector<std::string> countries_;
    std::string countriesBase_ = "en";   // "countries_base": the default language
    char addSearch_[64] = {};            // Add language: the search field
    char addOther_[48] = {};             //               a folder name of your own
    std::string addPick_;                //               the folder to create
    std::vector<std::size_t> dupRows_;   // Duplicate rows: the rows, by vnum
    std::int64_t dupFirst_ = 0;          //                 the first new vnum
    bool dupByTens_ = false;             //                 move by tens (+0..+9 stay in place)
    int picked_ = -1;
    bool allCountries_ = false;
    HWND window_;
    std::filesystem::path folder_;
    std::optional<app::SqlConfig> sql_;   // the folder's "sql" section: Pack from database needs it, Copy rows as SQL uses its table names
    app::LoadedProfile profile_;
    app::ProfileSearch search_;
    std::vector<app::ProfileListing> profiles_;
    std::string pendingProfile_;
    bool pendingConvert_ = false;
    struct Conversion
    {
        std::string ref;
        std::unique_ptr<Schema> schema;
        std::vector<std::pair<const Proto*, std::vector<Row>>> files;
    };
    std::optional<Conversion> conversion_;
    std::unique_ptr<Schema> schema_;
    std::vector<ProtoTab> tabs_;
    std::size_t active_ = 0;
    app::Codepages codepages_;
    std::string error_;
    bool openError_ = false;
    std::wstring title_;
    MassUpdate massUpdate_;
    std::optional<std::size_t> selectTab_;

    After after_ = After::None;
    std::filesystem::path afterPath_;
    bool allowClose_ = false;
    std::vector<std::size_t> saveQueue_;
    app::SaveOptions saveOptions_;
    std::string modal_;        // popup to open on the next frame
    std::string modalText_;
    std::string saveMessage_;
    std::optional<std::vector<std::size_t>> saveAfterFrame_;
    bool closeAfterFrame_ = false;
    bool closeFilesAfterFrame_ = false;
};

std::optional<std::filesystem::path> PickFolder(HWND owner, const wchar_t* title = L"Open a folder with proto txt files");
// --automate: the answer the next PickFolder or PickFile gives instead of showing the dialog.
void QueuePick(std::filesystem::path path);
// A path dropped on the window; App::Frame opens it.
void QueueDrop(std::filesystem::path path);
std::optional<std::filesystem::path> PickFile(HWND owner, const wchar_t* title);

}
