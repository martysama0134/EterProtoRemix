#include "Transport.h"

#include "Subprocess.h"

#include <eterproto/Text.h>

#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace eterproto::app {
namespace {

std::optional<std::filesystem::path> SearchPath(std::string_view name)
{
    const auto* const path = std::getenv("PATH");
    if (!path)
        return std::nullopt;
    const std::string_view entries(path);
    std::size_t start = 0;
    while (start <= entries.size())
    {
        const auto end = std::min(entries.find(';', start), entries.size());
        const auto dir = entries.substr(start, end - start);
        if (!dir.empty())
        {
            std::error_code ec;
            const auto candidate = std::filesystem::path(dir) / name;
            if (std::filesystem::exists(candidate, ec))
                return candidate;
        }
        start = end + 1;
    }
    return std::nullopt;
}

}

std::optional<std::filesystem::path> FindLocalCli(const SqlConfig& config, const std::filesystem::path& exeDir)
{
    std::error_code ec;
    if (!config.cli.empty())
    {
        const auto configured = PathFromUtf8(config.cli);
        if (std::filesystem::exists(configured, ec))
            return configured;
        return SearchPath(config.cli);
    }

    const auto bundled = exeDir / "bin" / "mariadb" / "mariadb.exe";
    if (std::filesystem::exists(bundled, ec))
        return bundled;
    for (const auto* const name : { "mariadb.exe", "mysql.exe" })
        if (const auto found = SearchPath(name))
            return found;
    for (const auto* const root : { "C:/Program Files/MariaDB", "C:/Program Files/MySQL" })
    {
        if (!std::filesystem::exists(root, ec))
            continue;
        for (const auto& entry : std::filesystem::directory_iterator(root, ec))
            for (const auto* const name : { "bin/mariadb.exe", "bin/mysql.exe" })
                if (const auto candidate = entry.path() / name; std::filesystem::exists(candidate, ec))
                    return candidate;
    }
    return std::nullopt;
}

SqlTransport::SqlTransport(SqlConfig config, std::filesystem::path exeDir)
    : config_(std::move(config))
    , exeDir_(std::move(exeDir))
{
}

std::vector<std::string> SqlTransport::Command() const
{
    // --defaults-extra-file must be the first client option, or the client rejects it.
    std::vector<std::string> clientArgs;
    if (!config_.defaultsFile.empty())
        clientArgs.push_back("--defaults-extra-file=" + config_.defaultsFile);
    clientArgs.insert(clientArgs.end(), { "--batch", "--skip-column-names", "--default-character-set=" + config_.charset, config_.database });
    if (config_.via == "ssh")
    {
        // ssh keeps the first value of an option, so BatchMode=yes goes before the user's options.
        std::vector<std::string> command{ "ssh", "-o", "BatchMode=yes" };
        command.insert(command.end(), config_.sshOptions.begin(), config_.sshOptions.end());
        command.push_back(config_.host);
        auto remote = config_.cli;
        for (const auto& arg : clientArgs)
        {
            remote += ' ';
            remote += QuotePosixArg(arg);
        }
        command.push_back(std::move(remote));
        return command;
    }

    const auto cli = FindLocalCli(config_, exeDir_);
    if (!cli)
        throw std::runtime_error("no mariadb/mysql client found: set \"cli\" in eterproto.json, install the MariaDB client, or put mariadb.exe in bin\\mariadb next to eterproto-cli.exe");
    std::vector<std::string> command{ eterproto::PathToUtf8(*cli) };
    command.insert(command.end(), clientArgs.begin(), clientArgs.end());
    return command;
}

std::string SqlTransport::Run(std::string_view input) const
{
    const auto result = RunProcess(Command(), input);
    if (result.exitCode != 0)
        throw std::runtime_error("SQL client failed (exit " + std::to_string(result.exitCode) + "): " + std::string(Trim(result.err)));
    return result.out;
}

}
