#include "TextDoc.h"

#include <eterproto/Text.h>
#include <eterproto/Tsv.h>

#include <algorithm>
#include <cstdint>

#include <stdexcept>

namespace eterproto::app {
namespace {

// Kit cell k sits after the tabs that the kit trims away with the line's leading whitespace.
std::size_t LeadingTabs(std::string_view line)
{
    std::size_t tabs = 0;
    for (const auto c : line)
    {
        if (c == '\t')
            ++tabs;
        else if (c != ' ')
            break;
    }
    return tabs;
}

std::string PatchCells(std::string_view line, const RecordPatch& patch)
{
    std::vector<std::string> cells;
    std::size_t start = 0;
    while (true)
    {
        const auto tab = line.find('\t', start);
        cells.emplace_back(line.substr(start, tab == std::string_view::npos ? std::string_view::npos : tab - start));
        if (tab == std::string_view::npos)
            break;
        start = tab + 1;
    }
    const auto shift = LeadingTabs(line);
    for (const auto& [index, text] : patch.cells)
    {
        const auto raw = index + shift;
        if (cells.size() <= raw)
            cells.resize(raw + 1);
        cells[raw] = text;
    }
    std::string out;
    for (std::size_t i = 0; i < cells.size(); ++i)
    {
        if (i)
            out += '\t';
        out += cells[i];
    }
    return out;
}

}

TextDoc::TextDoc(std::string bytes)
    : bytes_(std::move(bytes))
{
    std::size_t start = 0;
    std::size_t crlf = 0;
    std::size_t lf = 0;
    while (start < bytes_.size())
    {
        const auto newline = bytes_.find('\n', start);
        Line line;
        line.begin = start;
        if (newline == std::string::npos)
        {
            line.end = bytes_.size();
            start = bytes_.size();
        }
        else
        {
            const auto cr = newline > start && bytes_[newline - 1] == '\r';
            line.end = cr ? newline - 1 : newline;
            line.ending = cr ? 2 : 1;
            ++(cr ? crlf : lf);
            start = newline + 1;
        }
        lines_.push_back(line);
    }
    crlf_ = crlf >= lf;

    // Same state machine as TsvTable::Parse.
    auto quoted = false;
    for (std::size_t i = 0; i < lines_.size(); ++i)
    {
        const auto line = TrimChars(Content(i), " \t\r\n");
        if (line.empty() || (!quoted && line.front() == '#'))
            continue;
        if (!quoted)
            records_.push_back(Record{ i, 1, false });
        auto& record = records_.back();
        record.lineCount = i - record.firstLine + 1;
        for (std::size_t c = 0; c < line.size(); ++c)
        {
            if (line[c] != '"')
                continue;
            record.quoted = true;
            if (!quoted)
                quoted = true;
            else if (c + 1 < line.size() && line[c + 1] == '"')
                ++c;
            else
                quoted = false;
        }
    }
}

std::string_view TextDoc::Content(std::size_t line) const
{
    const auto& span = lines_.at(line);
    return std::string_view(bytes_).substr(span.begin, span.end - span.begin);
}

std::string_view TextDoc::Ending(std::size_t line) const
{
    const auto& span = lines_.at(line);
    return std::string_view(bytes_).substr(span.end, span.ending);
}

std::string_view TextDoc::RecordText(std::size_t index) const
{
    const auto& record = records_.at(index);
    const auto begin = lines_[record.firstLine].begin;
    const auto end = lines_[record.firstLine + record.lineCount - 1].end;
    return std::string_view(bytes_).substr(begin, end - begin);
}

std::string_view TextDoc::Newline() const noexcept
{
    return crlf_ ? "\r\n" : "\n";
}

std::optional<SortedText> SortRecordsByKey(const TextDoc& doc, std::size_t keyCell)
{
    const auto count = doc.RecordCount();
    if (count < 3)
        return std::nullopt;
    std::vector<std::uint64_t> keys(count, 0);
    auto ordered = true;
    for (std::size_t record = 1; record < count; ++record)
    {
        const auto table = TsvTable::Parse(doc.RecordText(record));
        if (table.RowCount() == 0 || table.Row(0).size() <= keyCell)
            return std::nullopt;
        const auto cell = TrimChars(table.Row(0)[keyCell], " ");
        std::size_t digits = 0;
        std::uint64_t key = 0;
        for (; digits < cell.size() && digits < 18 && cell[digits] >= '0' && cell[digits] <= '9'; ++digits)
            key = key * 10 + static_cast<std::uint64_t>(cell[digits] - '0');
        if (digits == 0)
            return std::nullopt;
        keys[record] = key;
        ordered = ordered && (record == 1 || keys[record - 1] <= key);
    }
    if (ordered)
        return std::nullopt;

    // Each data record with the lines between it and the record before it; endings kept, a missing last one added.
    const auto lines = [&](std::size_t from, std::size_t to) {
        std::string text;
        for (auto line = from; line < to; ++line)
        {
            text += doc.Content(line);
            const auto ending = doc.Ending(line);
            text += ending.empty() ? doc.Newline() : ending;
        }
        return text;
    };
    const auto endOf = [&](std::size_t record) { return doc.RecordAt(record).firstLine + doc.RecordAt(record).lineCount; };
    std::vector<std::size_t> order(count - 1);
    for (std::size_t i = 0; i < order.size(); ++i)
        order[i] = i + 1;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return keys[a] < keys[b]; });

    SortedText sorted;
    sorted.newIndexOf.assign(count, 0);
    sorted.text = lines(0, endOf(0));
    for (std::size_t i = 0; i < order.size(); ++i)
    {
        sorted.text += lines(endOf(order[i] - 1), endOf(order[i]));
        sorted.newIndexOf[order[i]] = i + 1;
    }
    sorted.text += lines(endOf(count - 1), doc.LineCount());
    if (doc.LineCount() && doc.Ending(doc.LineCount() - 1).empty())
        sorted.text.resize(sorted.text.size() - doc.Newline().size());
    return sorted;
}

std::string Render(const TextDoc& doc, std::span<const RecordPatch> patches, std::span<const std::string> appended)
{
    std::vector<const RecordPatch*> byRecord(doc.RecordCount(), nullptr);
    for (const auto& patch : patches)
    {
        if (patch.record >= doc.RecordCount())
            throw std::out_of_range("record patch past the end of the document");
        if (byRecord[patch.record])
            throw std::logic_error("two patches for one record");
        byRecord[patch.record] = &patch;
    }

    std::string out;
    out.reserve(doc.Bytes().size() + 64);
    std::size_t lastEnding = 0;
    const auto emit = [&](std::string_view content, std::string_view ending) {
        out += content;
        out += ending;
        lastEnding = ending.size();
    };

    std::size_t record = 0;
    for (std::size_t line = 0; line < doc.LineCount();)
    {
        if (record >= doc.RecordCount() || doc.RecordAt(record).firstLine != line)
        {
            emit(doc.Content(line), doc.Ending(line));
            ++line;
            continue;
        }
        const auto& info = doc.RecordAt(record);
        const auto* const patch = byRecord[record];
        ++record;
        if (!patch)
        {
            for (std::size_t i = 0; i < info.lineCount; ++i)
                emit(doc.Content(line + i), doc.Ending(line + i));
        }
        else if (!patch->remove)
        {
            const auto ending = doc.Ending(line + info.lineCount - 1);
            if (patch->whole)
                emit(*patch->whole, ending);
            else if (info.quoted || info.lineCount != 1)
                throw std::logic_error("cell patch on a quoted or multi-line record");
            else
                emit(PatchCells(doc.Content(line), *patch), ending);
        }
        line += info.lineCount;
    }

    const auto finalNewline = doc.LineCount() == 0 || !doc.Ending(doc.LineCount() - 1).empty();
    if (!appended.empty())
    {
        if (!out.empty() && lastEnding == 0)
            out += doc.Newline();
        for (const auto& text : appended)
            emit(text, doc.Newline());
    }
    if (!finalNewline && lastEnding)
        out.resize(out.size() - lastEnding);
    return out;
}

}
