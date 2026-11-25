#include "WriteSettings.h"

#include <algorithm>
#include <cstring>

namespace eterproto::app {
namespace {

std::string ReadableNames(const Proto& proto)
{
    std::string names;
    for (const auto* const layout : proto.binary->Readable())
        names += (names.empty() ? "" : ", ") + layout->Display();
    return names;
}

}

std::map<std::string, WriteOptions> WriteOptionsFor(const Schema& schema, const std::vector<std::pair<std::string, std::string>>& writeStructs,
    const std::optional<std::string>& compress, const AppConfig& config, const std::string& profileName, const ProfileSearch& search,
    std::vector<std::string>* warnings)
{
    std::map<std::string, WriteOptions> out;
    const auto layoutOf = [&](const Proto& proto, const std::string& name) -> const Layout* {
        const auto* const layout = proto.binary->FindReadable(name);
        if (!layout)
            throw WriteSettingsError(proto.name + " cannot write " + name + " (readable: " + ReadableNames(proto) + ")");
        return layout;
    };
    const auto binaryProto = [&](const std::string& name, const std::string& where) -> const Proto& {
        const auto* const proto = schema.FindProto(name);
        if (!proto || !proto->binary)
            throw WriteSettingsError("unknown proto \"" + name + "\" in " + where);
        return *proto;
    };

    // Profile names match whatever their case, like --schema does.
    for (const auto& [name, protos] : config.write)
    {
        if (_stricmp(name.c_str(), profileName.c_str()) != 0)
        {
            try
            {
                ResolveProfile(name, search);
            }
            catch (const std::exception&)
            {
                if (warnings)
                    warnings->push_back("eterproto.json: \"write\" names \"" + name + "\", which is not a profile");
            }
            continue;
        }
        for (const auto& [protoName, entry] : protos)
        {
            const auto& proto = binaryProto(protoName, "\"write\" of eterproto.json");
            auto& write = out[protoName];
            if (!entry.structName.empty())
                write.layout = layoutOf(proto, entry.structName);
            if (entry.compress)
                write.compress = *entry.compress == "snappy" ? Compression::Snappy : Compression::Lzo;
        }
    }

    std::vector<std::string> seen;
    for (const auto& [protoName, structName] : writeStructs)
    {
        if (std::find(seen.begin(), seen.end(), protoName) != seen.end())
            throw WriteSettingsError("--write-struct names " + protoName + " twice");
        seen.push_back(protoName);
        out[protoName].layout = layoutOf(binaryProto(protoName, "--write-struct"), structName);
    }
    if (compress)
        for (const auto& proto : schema.Protos())
            if (proto.binary)
                out[proto.name].compress = *compress == "snappy" ? Compression::Snappy : Compression::Lzo;
    return out;
}

}
