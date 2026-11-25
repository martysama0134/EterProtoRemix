#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eterproto {

struct Issue
{
    std::size_t row = 0;
    std::string column;
    std::string token;
    std::string message;
    bool warning = false;
};

inline std::string Describe(const Issue& issue, std::string_view source)
{
    std::string text(source);
    if (issue.row)
    {
        text += text.empty() ? "row " : ":";
        text += std::to_string(issue.row);
    }
    if (!issue.column.empty())
    {
        if (!text.empty())
            text += ' ';
        text += issue.column;
    }
    text += ": ";
    text += issue.message;
    if (!issue.token.empty())
    {
        text += " \"";
        text += issue.token;
        text += '"';
    }
    return text;
}

class ParseError : public std::runtime_error
{
public:
    explicit ParseError(Issue issue)
        : std::runtime_error(Describe(issue, {}))
        , issue_(std::move(issue))
    {
    }

    const Issue& Detail() const noexcept { return issue_; }

private:
    Issue issue_;
};

class Context
{
public:
    explicit Context(bool lenient = false)
        : lenient_(lenient)
    {
    }

    std::size_t row = 0;
    std::string_view column;

    bool Lenient() const noexcept { return lenient_; }
    bool Stopped() const noexcept { return stop_ != kNoStop; }
    const Issue& StopIssue() const { return issues_[stop_]; }
    const std::vector<Issue>& Issues() const noexcept { return issues_; }

    // Never throws: the db server builds with -fno-exceptions. Parsers check Stopped().
    void Fail(std::string_view token, std::string message, bool fatal = false)
    {
        issues_.push_back(Issue{ row, std::string(column), std::string(token), std::move(message) });
        if ((!lenient_ || fatal) && stop_ == kNoStop)
            stop_ = issues_.size() - 1;
    }

    void Warn(std::string_view token, std::string message)
    {
        issues_.push_back(Issue{ row, std::string(column), std::string(token), std::move(message), true });
    }

private:
    static constexpr std::size_t kNoStop = static_cast<std::size_t>(-1);

    bool lenient_;
    std::size_t stop_ = kNoStop;
    std::vector<Issue> issues_;
};

}
