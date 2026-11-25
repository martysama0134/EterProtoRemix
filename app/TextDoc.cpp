#include "TextDoc.h"

#include <eterproto/Text.h>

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
