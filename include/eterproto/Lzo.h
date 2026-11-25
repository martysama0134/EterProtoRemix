#pragma once

// LZO1X through lzokay (MIT). It writes lzo1x_999-like streams that every LZO1X decoder reads, and reads
// what liblzo wrote, so the clients and files packed by earlier versions are unaffected.
#include <lzokay.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace eterproto {

inline std::vector<std::byte> LzoCompress(std::span<const std::byte> input)
{
    // lzokay writes 11 11 00 00 for no input, which liblzo's fast decoder (the clients') misreads.
    if (input.empty())
        return { std::byte{ 0x11 }, std::byte{ 0 }, std::byte{ 0 } };
    std::vector<std::byte> output(lzokay::compress_worst_size(input.size()));
    std::size_t outputSize = 0;
    const auto result = lzokay::compress(reinterpret_cast<const std::uint8_t*>(input.data()), input.size(),
        reinterpret_cast<std::uint8_t*>(output.data()), output.size(), outputSize);
    if (result != lzokay::EResult::Success)
        throw std::runtime_error("lzo compression failed");
    output.resize(outputSize);
    return output;
}

inline std::vector<std::byte> LzoDecompress(std::span<const std::byte> input, std::size_t expectedSize)
{
    std::vector<std::byte> output(expectedSize);
    std::size_t outputSize = 0;
    const auto result = lzokay::decompress(reinterpret_cast<const std::uint8_t*>(input.data()), input.size(),
        reinterpret_cast<std::uint8_t*>(output.data()), output.size(), outputSize);
    if (result != lzokay::EResult::Success || outputSize != expectedSize)
        throw std::runtime_error("corrupt lzo data");
    return output;
}

}
