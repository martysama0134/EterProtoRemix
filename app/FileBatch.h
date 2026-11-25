#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace eterproto::app {

struct BatchResult
{
    std::vector<std::filesystem::path> written;
    std::vector<std::filesystem::path> backups;
};

// A replacement failed after others succeeded; done says what was already replaced and backed up.
class BatchError : public std::runtime_error
{
public:
    BatchError(const std::string& message, BatchResult result) : std::runtime_error(message), done(std::move(result)) {}
    BatchResult done;
};

// Files that are written together: every <target>.tmp first (folders created), then the backups, then the
// replacements. A failure before any replacement removes the temp files and changes nothing; one during the
// replacements removes the remaining temp files and throws BatchError.
class FileBatch
{
public:
    void Add(std::filesystem::path target, std::string content);
    bool Empty() const noexcept { return files_.empty(); }
    BatchResult Commit(bool backup);

private:
    std::vector<std::pair<std::filesystem::path, std::string>> files_;
};

}
