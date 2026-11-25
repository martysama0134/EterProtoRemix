#pragma once

#include <eterproto/Schema.h>

#include <string>

namespace eterproto::app {

struct GenOptions
{
    std::string proto;
    std::string structName;
    std::string bind;
    std::string ns;
    std::string include = "eterproto/Server.h";
    std::string schemaFile;
};

std::string GenerateHeader(const Schema& schema, const GenOptions& options);

}
