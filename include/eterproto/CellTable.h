#pragma once

#include <cstddef>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace eterproto {

// Cells are views into a std::vector<char>, whose buffer survives moves (std::string's SSO would not).
class CellTable
{
public:
    CellTable() = default;
    CellTable(const CellTable&) = delete;
    CellTable& operator=(const CellTable&) = delete;
    CellTable(CellTable&&) noexcept = default;
    CellTable& operator=(CellTable&&) noexcept = default;

    std::size_t RowCount() const noexcept { return rowBegin_.empty() ? 0 : rowBegin_.size() - 1; }

    std::span<const std::string_view> Row(std::size_t index) const
    {
        return { cells_.data() + rowBegin_[index], rowBegin_[index + 1] - rowBegin_[index] };
    }

protected:
    void BeginRow()
    {
        pendingRows_.push_back(spans_.size());
        cellStart_ = storage_.size();
    }

    void EndCell()
    {
        spans_.emplace_back(cellStart_, storage_.size() - cellStart_);
        cellStart_ = storage_.size();
    }

    void Append(char c) { storage_.push_back(c); }

    void Append(std::string_view text) { storage_.insert(storage_.end(), text.begin(), text.end()); }

    void Finalize()
    {
        cells_.reserve(spans_.size());
        for (const auto& [offset, length] : spans_)
            cells_.emplace_back(storage_.data() + offset, length);
        rowBegin_ = std::move(pendingRows_);
        rowBegin_.push_back(spans_.size());
        spans_.clear();
    }

private:
    std::vector<char> storage_;
    std::vector<std::pair<std::size_t, std::size_t>> spans_;
    std::vector<std::size_t> pendingRows_;
    std::vector<std::string_view> cells_;
    std::vector<std::size_t> rowBegin_;
    std::size_t cellStart_ = 0;
};

}
