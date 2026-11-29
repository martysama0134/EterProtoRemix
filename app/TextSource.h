#pragma once

#include "Countries.h"
#include "EditTable.h"
#include "TextDoc.h"

#include <eterproto/Context.h>
#include <eterproto/Model.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace eterproto::app {

class ChangedOnDiskError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

// The tokens of a txt cell the schema doesn't define (see Unknown); empty for other kinds.
Unknown UnknownTokens(const Column& column, const Row& row, std::string_view text);

// <file>.bak-YYYYMMDD-HHMMSS, with -2, -3... when that name is taken.
std::filesystem::path BackupPath(const std::filesystem::path& path);

struct SaveOptions
{
    bool backup = true;
    bool force = false;
    bool normalized = false;
};

struct SaveResult
{
    std::vector<std::filesystem::path> written;
    std::vector<std::filesystem::path> backups;
};

// Where the locale names come from: names (the file that is edited and saved) and root, read for names the first one
// lacks. An empty root means none. text: the proto txt when it isn't dir/<txtFile> (a file opened by itself).
struct NamesLayout
{
    std::filesystem::path names;
    std::filesystem::path root;
    std::filesystem::path text;
};

// A proto's txt + names files: lenient load into an EditTable, save that rewrites only what changed.
class TextSource
{
public:
    // Throws std::runtime_error if the txt can't be read. A missing names file is fine.
    static TextSource Open(const Proto& proto, const std::filesystem::path& dir);
    // One country's names (layout.names) over the root names; saving never writes the root file.
    static TextSource Open(const Proto& proto, const std::filesystem::path& dir, const NamesLayout& layout);
    // Country mode: LOCALE_NAME holds the root names (dir/<names>) and each country's names (dir/<cc>/<names>) are an
    // extra column after the proto's own. A country cell's extra is 1 when the file has a line for the vnum, else 0
    // (its text is then empty and Fallback gives what is shown). Throws for a names file that can't be read.
    static TextSource OpenCountries(const Proto& proto, const std::filesystem::path& dir, std::vector<std::string> countries);
    // Rows read from a binary in dir: shown as if dir held the txt and names files; Save writes both there (each with
    // its backup when it exists), edited or not.
    static TextSource FromBinary(const Proto& proto, const std::filesystem::path& dir, const std::vector<Row>& rows);
    // A names file dropped on the tab: the names of the vnums it has replace the current ones (one undo step), in the
    // root LOCALE_NAME or in a country's column. Saving writes the tab's own names files, never the dropped one; when
    // the dropped file is the country's own file it is re-read first (it changed on disk), and names the table has
    // but it lacks are written back on the next save.
    // Returns the number of rows changed or matched; throws when the file can't be read.
    std::size_t ReplaceNames(const std::filesystem::path& file, std::optional<std::size_t> country);
    // Save writes although nothing was edited: rows from a binary not saved yet, or a country file that lacks names
    // the table shows.
    bool PendingWrite() const noexcept { return pendingWrite_ || countriesPending_; }
    // The proto txt this source reads and saves.
    std::filesystem::path TextFile() const { return ProtoPath(); }
    const std::vector<std::string>& Countries() const noexcept { return countryCodes_; }
    std::size_t CountryColumn(std::size_t index) const noexcept { return proto_->columns.size() + index; }
    // The name a country cell without its own line shows: the root name (or the Korean one) and where it came from.
    std::pair<std::string, NameFrom> Fallback(std::size_t row, std::size_t countryIndex) const;
    // The root names file was there when opened (or has been saved since).
    bool HasRootNames() const noexcept { return names_.has_value(); }
    // "Use fallback": drops the country's own name for the row (one undoable edit).
    void ClearName(std::size_t row, std::size_t column);
    // The country's names file as Save would write it; empty when there is no file and nothing to put in one.
    std::string RenderCountry(std::size_t index, bool normalized = false) const;

    EditTable& Table() noexcept { return table_; }
    const EditTable& Table() const noexcept { return table_; }
    const Proto& Schema() const noexcept { return *proto_; }
    const std::filesystem::path& Dir() const noexcept { return dir_; }

    // Load issues; row = file record number + 1, as the CLI reports them.
    const std::vector<Issue>& Issues() const noexcept { return issues_; }
    // The table row an issue belongs to, or kNoColumn for the header and skipped rows.
    std::size_t IssueRow(const Issue& issue) const;
    // The 1-based physical line in the txt as it was loaded (comments and quoted line breaks count), 0 if none.
    std::size_t IssueLine(const Issue& issue) const;

    std::string RenderProto(bool normalized = false) const;
    // Empty when there is no names file and nothing to put in one.
    std::string RenderNames(bool normalized = false) const;
    // Throws ChangedOnDiskError when a file changed since it was read, unless options.force.
    SaveResult Save(const SaveOptions& options);

private:
    struct Stamp
    {
        bool exists = false;
        std::uintmax_t size = 0;
        std::filesystem::file_time_type time;
    };

    // One country's names file in country mode.
    struct CountryNames
    {
        std::string code;
        std::filesystem::path path;
        std::optional<TextDoc> doc;
        std::map<std::uint32_t, std::size_t> recordOf;
        std::map<std::uint32_t, std::string> text;
        Stamp stamp;
    };

    TextSource(const Proto& proto, std::filesystem::path dir);
    // protoBytes / namesBytes: the files' content when it doesn't come from disk (a binary's rows).
    static TextSource Open(const Proto& proto, const std::filesystem::path& dir, const NamesLayout& layout, std::vector<std::string> countries,
        std::optional<std::string> protoBytes = std::nullopt, std::optional<std::string> namesBytes = std::nullopt);
    void IndexNames();
    std::filesystem::path ProtoPath() const;
    std::filesystem::path NamesPath() const;
    static Stamp StampOf(const std::filesystem::path& path);
    bool CellChanged(std::size_t row, std::size_t column) const;
    std::string RewriteRecord(std::size_t row, std::size_t record) const;

    const Proto* proto_;
    std::filesystem::path dir_;
    TextDoc doc_{ std::string() };
    std::optional<TextDoc> names_;
    EditTable table_;
    std::vector<std::size_t> recordOf_;          // table row -> txt record, for rows in the file
    std::vector<std::size_t> loadRowOfRecord_;   // txt record at load -> table row
    std::vector<std::size_t> loadLineOfRecord_;  // txt record at load -> 1-based first line
    std::map<std::uint32_t, std::size_t> namesRecordOf_;
    std::map<std::uint32_t, std::string> namesText_;
    std::filesystem::path namesPath_;                       // empty: dir / proto.namesFile
    std::optional<std::map<std::uint32_t, std::string>> rootNames_;
    std::vector<CountryNames> countries_;
    bool pendingWrite_ = false;   // from a binary: the txt files are written on the next save, edited or not
    bool countriesPending_ = false;   // a re-read country file lacks names the table has
    std::filesystem::path textPath_;   // empty: dir / proto.txtFile
    std::vector<std::string> countryCodes_;
    std::vector<Issue> issues_;
    Stamp protoStamp_;
    Stamp namesStamp_;
};

}
