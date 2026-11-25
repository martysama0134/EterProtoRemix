#include "Commands.h"
#include "Profiles.h"

#include <eterproto/Binary.h>
#include <eterproto/File.h>
#include <eterproto/Schema.h>

#include <cstring>
#include <iostream>
#include <span>
#include <stdexcept>

namespace {

std::vector<eterproto::Row> LoadDump(const eterproto::Proto& proto, const eterproto::Layout& layout, const std::filesystem::path& path)
{
    const auto file = eterproto::ReadFile(path);
    if (!file || file->size() < 8)
        throw std::runtime_error("cannot read " + eterproto::PathToUtf8(path));
    std::uint32_t header[2] = {};
    std::memcpy(header, file->data(), sizeof(header));
    if (header[1] != layout.size)
        throw std::runtime_error(eterproto::PathToUtf8(path) + ": record size " + std::to_string(header[1]) + ", but " + layout.name + " is " + std::to_string(layout.size));
    if (file->size() != 8 + std::size_t{ header[0] } * header[1])
        throw std::runtime_error(eterproto::PathToUtf8(path) + " is truncated");

    const auto binding = eterproto::Bind(proto, layout);
    const auto bytes = std::as_bytes(std::span(*file)).subspan(8);
    std::vector<eterproto::Row> rows(header[0]);
    for (std::size_t i = 0; i < rows.size(); ++i)
        eterproto::DecodeRecord(proto, binding, bytes.subspan(i * layout.size, layout.size), rows[i]);
    return rows;
}

}

int main(int argc, char** argv)
{
    if (argc != 5)
    {
        std::cerr << "usage: eterproto_dumpdiff <schema> <item|mob> <old.bin> <new.bin>\n";
        return 1;
    }
    try
    {
        const auto schema = eterproto::app::LoadProfileSchema(argv[1], {});   // integration/server/server-kit.json has the server structs
        const auto& proto = schema.GetProto(argv[2]);
        if (!proto.server)
            throw std::runtime_error(proto.name + " has no server struct in the schema");
        const auto left = LoadDump(proto, *proto.server, argv[3]);
        const auto right = LoadDump(proto, *proto.server, argv[4]);
        eterproto::app::Report report;
        const auto differences = eterproto::app::Diff(proto, left, right, report);
        for (const auto& line : report.lines)
            std::cout << line << '\n';
        std::cout << differences << " differences\n";
        return differences == 0 ? 0 : 4;
    }
    catch (const std::exception& error)
    {
        std::cerr << "error: " << error.what() << '\n';
        return 3;
    }
}
