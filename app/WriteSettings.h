#pragma once

#include "Commands.h"
#include "Config.h"
#include "Profiles.h"

#include <eterproto/Schema.h>

#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace eterproto::app {

// A --write-struct, --compress or "write" value that names no readable layout or no proto.
class WriteSettingsError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

// What pack writes per proto: --write-struct / --compress, then "write" for this profile in eterproto.json, then the
// schema. Everything is checked before any file is read or written. A "write" key that names no profile at all is a
// typo worth a warning (added to warnings).
std::map<std::string, WriteOptions> WriteOptionsFor(const Schema& schema, const std::vector<std::pair<std::string, std::string>>& writeStructs,
    const std::optional<std::string>& compress, const AppConfig& config, const std::string& profileName, const ProfileSearch& search,
    std::vector<std::string>* warnings);

}
