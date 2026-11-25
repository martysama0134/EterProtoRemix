#pragma once

#include <snappy.h>

#include <cstddef>
#include <span>
#include <stdexcept>
#include <vector>

namespace eterproto {

// Raw Snappy (not the framing format), as the r199 and r207 clients store it in MCSP blocks.
inline std::vector<std::byte> SnappyCompress(std::span<const std::byte> raw)
{
    std::vector<std::byte> out(snappy::MaxCompressedLength(raw.size()));
    std::size_t size = 0;
    snappy::RawCompress(reinterpret_cast<const char*>(raw.data()), raw.size(), reinterpret_cast<char*>(out.data()), &size);
    out.resize(size);
    return out;
}

// The stream's own length must equal realSize before anything is written, so a bad header cannot overflow the output.
inline std::vector<std::byte> SnappyDecompress(std::span<const std::byte> compressed, std::size_t realSize)
{
    const auto* const data = reinterpret_cast<const char*>(compressed.data());
    std::size_t length = 0;
    if (!snappy::GetUncompressedLength(data, compressed.size(), &length))
        throw std::runtime_error("Snappy stream is corrupt");
    if (length != realSize)
        throw std::runtime_error("Snappy length does not match the block size");
    std::vector<std::byte> out(realSize);
    if (!snappy::RawUncompress(data, compressed.size(), reinterpret_cast<char*>(out.data())))
        throw std::runtime_error("Snappy stream is corrupt");
    return out;
}

}
