#include <doctest/doctest.h>

#include "FileBatch.h"

#include <eterproto/File.h>

#include <filesystem>
#include <random>
#include <string>

using eterproto::app::BatchError;
using eterproto::app::FileBatch;

namespace {

class TempDir
{
public:
    TempDir()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("eterproto_batch_" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() { std::filesystem::remove_all(path_); }
    const std::filesystem::path& Path() const { return path_; }

private:
    std::filesystem::path path_;
};

std::size_t Count(const std::filesystem::path& dir, std::string_view part)
{
    std::size_t count = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(dir))
        count += entry.path().filename().string().find(part) != std::string::npos ? 1 : 0;
    return count;
}

}

TEST_CASE("FileBatch writes all files and backs up existing ones")
{
    const TempDir dir;
    REQUIRE(eterproto::WriteFile(dir.Path() / "a.txt", "old"));
    FileBatch batch;
    batch.Add(dir.Path() / "a.txt", "new a");
    batch.Add(dir.Path() / "de" / "b.txt", "new b");
    const auto result = batch.Commit(true);
    CHECK(result.written.size() == 2);
    REQUIRE(result.backups.size() == 1);
    CHECK(eterproto::ReadFile(result.backups[0]) == "old");
    CHECK(eterproto::ReadFile(dir.Path() / "a.txt") == "new a");
    CHECK(eterproto::ReadFile(dir.Path() / "de" / "b.txt") == "new b");
    CHECK(Count(dir.Path(), ".tmp") == 0);

    FileBatch quiet;
    quiet.Add(dir.Path() / "a.txt", "newer");
    CHECK(quiet.Commit(false).backups.empty());
}

TEST_CASE("A failed temp write writes nothing")
{
    const TempDir dir;
    REQUIRE(eterproto::WriteFile(dir.Path() / "a.txt", "old"));
    REQUIRE(eterproto::WriteFile(dir.Path() / "blocker", "a file where a folder should be"));
    FileBatch batch;
    batch.Add(dir.Path() / "a.txt", "new");
    batch.Add(dir.Path() / "blocker" / "b.txt", "new");
    CHECK_THROWS_WITH(batch.Commit(true), doctest::Contains("nothing was written"));
    CHECK(eterproto::ReadFile(dir.Path() / "a.txt") == "old");
    CHECK(Count(dir.Path(), ".tmp") == 0);
    CHECK(Count(dir.Path(), ".bak") == 0);
}

TEST_CASE("A failed replacement names the files already replaced")
{
    const TempDir dir;
    std::filesystem::create_directories(dir.Path() / "b.txt" / "inside");
    FileBatch batch;
    batch.Add(dir.Path() / "a.txt", "new a");
    batch.Add(dir.Path() / "b.txt", "new b");
    try
    {
        batch.Commit(false);
        FAIL("expected a BatchError");
    }
    catch (const BatchError& error)
    {
        CHECK(std::string(error.what()).find("already replaced: " + eterproto::PathToUtf8(dir.Path() / "a.txt")) != std::string::npos);
        REQUIRE(error.done.written.size() == 1);
        CHECK(error.done.written[0] == dir.Path() / "a.txt");
    }
    CHECK(eterproto::ReadFile(dir.Path() / "a.txt") == "new a");
    CHECK(Count(dir.Path(), ".tmp") == 0);
}

TEST_CASE("A failed replacement leaves no backup of the files it did not replace")
{
    const TempDir dir;
    REQUIRE(eterproto::WriteFile(dir.Path() / "a.txt", "old a"));
    REQUIRE(eterproto::WriteFile(dir.Path() / "b.txt", "old b"));
    std::filesystem::permissions(dir.Path() / "b.txt", std::filesystem::perms::all, std::filesystem::perm_options::remove); // = read-only on Windows
    FileBatch batch;
    batch.Add(dir.Path() / "a.txt", "new a");
    batch.Add(dir.Path() / "b.txt", "new b");
    try
    {
        batch.Commit(true);
        FAIL("expected a BatchError");
    }
    catch (const BatchError& error)
    {
        REQUIRE(error.done.backups.size() == 1);
        CHECK(eterproto::ReadFile(error.done.backups[0]) == "old a");
    }
    std::filesystem::permissions(dir.Path() / "b.txt", std::filesystem::perms::owner_write, std::filesystem::perm_options::add);
    CHECK(Count(dir.Path(), ".bak") == 1);
    CHECK(eterproto::ReadFile(dir.Path() / "b.txt") == "old b");
}
