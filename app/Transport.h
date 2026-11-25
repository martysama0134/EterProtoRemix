#pragma once

#include "Config.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace eterproto::app {

std::optional<std::filesystem::path> FindLocalCli(const SqlConfig& config, const std::filesystem::path& exeDir);

class SqlTransport
{
public:
    SqlTransport(SqlConfig config, std::filesystem::path exeDir);

    std::vector<std::string> Command() const;
    std::string Run(std::string_view input) const;

private:
    SqlConfig config_;
    std::filesystem::path exeDir_;
};

}
