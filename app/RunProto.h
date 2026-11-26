#pragma once

#include "Cli.h"
#include "Commands.h"
#include "Config.h"

#include <eterproto/Context.h>
#include <eterproto/Schema.h>

#include <cstddef>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>

namespace eterproto::app {

// A command asked for the wrong way (exit 1), as opposed to bad data (exit 2).
class UsageError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

// What a run reads or writes, for its messages: item_proto.txt, item_proto (sql), item_proto.
std::string SourceName(const Paths& paths, Format format);
// "warning: ..." / "error: ..." lines and report entries for the issues [from, to) of ctx.
void ReportIssues(const Context& ctx, std::size_t from, std::size_t to, const std::string& source, Report& report);
// One proto of check, pack, unpack, convert or diff as eterproto-cli runs it; the GUI's Pack and Export SQL run it too.
// Returns the exit code (0, 2 bad data, 4 differences); an SQL run without an "sql" section throws UsageError.
int RunProto(const Proto& proto, const Options& options, const std::optional<SqlConfig>& sql, const std::filesystem::path& exeDir,
    const WriteOptions& write, Report& report);

}
