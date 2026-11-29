#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eterproto::app {

// One row of the kit's tokenizer (TsvTable::Parse) and the raw lines it came from.
struct Record
{
    std::size_t firstLine = 0;
    std::size_t lineCount = 1;
    bool quoted = false;
};

struct RecordPatch
{
    std::size_t record = 0;
    // Kit cell index -> new cell text; only for a one-line record without quotes.
    std::vector<std::pair<std::size_t, std::string>> cells;
    // Replaces the record's lines (without the final ending).
    std::optional<std::string> whole;
    bool remove = false;
};

// The bytes of a txt file split into lines and records, so a save can rewrite only what changed.
class TextDoc
{
public:
    explicit TextDoc(std::string bytes);

    const std::string& Bytes() const noexcept { return bytes_; }
    std::size_t RecordCount() const noexcept { return records_.size(); }
    const Record& RecordAt(std::size_t index) const { return records_.at(index); }
    // The record's lines with their inner endings, without the final one.
    std::string_view RecordText(std::size_t index) const;
    // The file's dominant line ending; CRLF on a tie or with no lines.
    std::string_view Newline() const noexcept;

    std::size_t LineCount() const noexcept { return lines_.size(); }
    std::string_view Content(std::size_t line) const;
    std::string_view Ending(std::size_t line) const;

private:
    struct Line
    {
        std::size_t begin = 0;
        std::size_t end = 0;
        std::size_t ending = 0;
    };

    std::string bytes_;
    std::vector<Line> lines_;
    std::vector<Record> records_;
    bool crlf_ = true;
};

// Untouched lines are copied byte for byte. Appended lines use doc.Newline(); the last line of the result
// ends with a newline only if the input's last line did (an empty input counts as ending with one).
std::string Render(const TextDoc& doc, std::span<const RecordPatch> patches, std::span<const std::string> appended);

// The records after the first (the header) in ascending order of the number at the start of their key cell (kit cell
// index; "100~200" sorts as 100), stable for equal keys. Comment and blank lines move with the record after them;
// those after the last record stay at the end. Every record keeps its bytes.
struct SortedText
{
    std::string text;
    std::vector<std::size_t> newIndexOf;   // old record index -> new
};
// nullopt when the records are already in order, or when a key is not a number (the file is left as it is).
std::optional<SortedText> SortRecordsByKey(const TextDoc& doc, std::size_t keyCell);

}
