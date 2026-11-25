#include "FileBatch.h"
#include "TextSource.h"

#include <eterproto/File.h>

#include <system_error>
#include <vector>

namespace eterproto::app {
namespace {

std::filesystem::path TempOf(std::filesystem::path path)
{
    return path += ".tmp";
}

}

void FileBatch::Add(std::filesystem::path target, std::string content)
{
    files_.emplace_back(std::move(target), std::move(content));
}

BatchResult FileBatch::Commit(bool backup)
{
    const auto removeTemps = [&](std::size_t from) {
        for (auto i = from; i < files_.size(); ++i)
        {
            std::error_code ignored;
            if (std::filesystem::is_regular_file(TempOf(files_[i].first), ignored))
                std::filesystem::remove(TempOf(files_[i].first), ignored);
        }
    };

    for (const auto& [target, content] : files_)
    {
        std::error_code ec;
        if (target.has_parent_path())
            std::filesystem::create_directories(target.parent_path(), ec);
        if (!WriteFile(TempOf(target), content))
        {
            removeTemps(0);
            throw std::runtime_error("cannot write " + PathToUtf8(TempOf(target)) + "; nothing was written");
        }
    }

    // A backup is only kept once its file is replaced: a file that stays as it was needs none.
    std::vector<std::filesystem::path> backupOf(files_.size());
    const auto removeBackups = [&](std::size_t from) {
        for (auto i = from; i < files_.size(); ++i)
        {
            std::error_code ignored;
            if (!backupOf[i].empty())
                std::filesystem::remove(backupOf[i], ignored);
        }
    };
    BatchResult result;
    if (backup)
        for (std::size_t i = 0; i < files_.size(); ++i)
        {
            const auto& target = files_[i].first;
            std::error_code ec;
            if (!std::filesystem::is_regular_file(target, ec))
                continue;
            const auto copy = BackupPath(target);
            std::filesystem::copy_file(target, copy, ec);
            if (ec)
            {
                removeTemps(0);
                removeBackups(0);
                throw std::runtime_error("cannot back up " + PathToUtf8(target) + ": " + ec.message() + "; nothing was written");
            }
            backupOf[i] = copy;
        }

    for (std::size_t i = 0; i < files_.size(); ++i)
    {
        const auto& target = files_[i].first;
        std::error_code ec;
        std::filesystem::rename(TempOf(target), target, ec);
        if (ec)
        {
            removeTemps(i);
            removeBackups(i);
            std::string done;
            for (const auto& file : result.written)
                done += (done.empty() ? "" : ", ") + PathToUtf8(file);
            throw BatchError("cannot replace " + PathToUtf8(target) + ": " + ec.message() + "; already replaced: " + (done.empty() ? "none" : done),
                std::move(result));
        }
        result.written.push_back(target);
        if (!backupOf[i].empty())
            result.backups.push_back(backupOf[i]);
    }
    files_.clear();
    return result;
}

}
