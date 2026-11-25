#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eterproto::app {

struct ProcessResult
{
    int exitCode = -1;
    std::string out;
    std::string err;
};

// env: variables to set (or replace) in the child's copy of this process's environment.
ProcessResult RunProcess(const std::vector<std::string>& argv, std::string_view input,
    const std::vector<std::pair<std::string, std::string>>& env = {});
std::string QuoteWindowsArg(std::string_view arg);
std::string QuotePosixArg(std::string_view arg);
std::filesystem::path ExecutablePath();
std::filesystem::path ExecutableDir();

}
