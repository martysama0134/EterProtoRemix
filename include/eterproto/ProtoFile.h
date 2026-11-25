#pragma once

#include "Compression.h"
#include "Lzo.h"
#include "Snappy.h"
#include "Tea.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace eterproto {

static_assert(std::endian::native == std::endian::little, "proto files are little-endian");

constexpr std::uint32_t FourCC(char a, char b, char c, char d)
{
    return static_cast<std::uint32_t>(static_cast<unsigned char>(a))
        | static_cast<std::uint32_t>(static_cast<unsigned char>(b)) << 8
        | static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << 16
        | static_cast<std::uint32_t>(static_cast<unsigned char>(d)) << 24;
}

inline constexpr std::uint32_t kBlockFourCC = FourCC('M', 'C', 'O', 'Z');
inline constexpr std::uint32_t kSnappyFourCC = FourCC('M', 'C', 'S', 'P');
inline constexpr std::uint32_t kItemFourCC = FourCC('M', 'I', 'P', 'X');
inline constexpr std::uint32_t kMobFourCC = FourCC('M', 'M', 'P', 'T');

struct ProtoPayload
{
    std::uint32_t count = 0;
    std::uint32_t stride = 0;
    std::vector<std::byte> data;
    Compression compression = Compression::Lzo;
};

namespace detail {

inline std::uint32_t ReadU32(std::span<const std::byte> bytes, std::size_t offset)
{
    if (offset + 4 > bytes.size())
        throw std::runtime_error("proto file is truncated");
    std::uint32_t value = 0;
    std::memcpy(&value, bytes.data() + offset, 4);
    return value;
}

inline void WriteU32(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value)
{
    std::memcpy(bytes.data() + offset, &value, 4);
}

inline void AppendU32(std::vector<std::byte>& bytes, std::uint32_t value)
{
    const auto offset = bytes.size();
    bytes.resize(offset + 4);
    WriteU32(bytes, offset, value);
}

}

// The encrypted part is [fourcc][compressed] padded to 8 bytes; the clients pad LZO with 15 spare bytes
// (compressedSize + 19) and Snappy with none (compressedSize + 4). 4 trailing bytes follow, as in the clients.
inline std::vector<std::byte> PackBlock(std::span<const std::byte> raw, const TeaKey& key, Compression compression = Compression::Lzo)
{
    const auto snappy = compression == Compression::Snappy;
    const auto fourcc = snappy ? kSnappyFourCC : kBlockFourCC;
    const auto compressed = snappy ? SnappyCompress(raw) : LzoCompress(raw);
    const auto encryptSize = TeaPadded(compressed.size() + (snappy ? 4 : 19));
    std::vector<std::byte> block(16 + 4 + encryptSize);
    detail::WriteU32(block, 0, fourcc);
    detail::WriteU32(block, 4, static_cast<std::uint32_t>(encryptSize));
    detail::WriteU32(block, 8, static_cast<std::uint32_t>(compressed.size()));
    detail::WriteU32(block, 12, static_cast<std::uint32_t>(raw.size()));
    detail::WriteU32(block, 16, fourcc);
    std::copy(compressed.begin(), compressed.end(), block.begin() + 20);
    TeaEncrypt(std::span(block).subspan(16, encryptSize), key);
    return block;
}

inline std::vector<std::byte> UnpackBlock(std::span<const std::byte> block, const TeaKey& key, Compression* found = nullptr)
{
    const auto fourcc = detail::ReadU32(block, 0);
    if (fourcc != kBlockFourCC && fourcc != kSnappyFourCC)
    {
        std::string name(4, '?');
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto c = static_cast<char>(fourcc >> (8 * i));
            name[i] = c >= 0x20 && c < 0x7F ? c : '?';
        }
        throw std::runtime_error("unknown block compression '" + name + "'");
    }
    const auto snappy = fourcc == kSnappyFourCC;
    if (found)
        *found = snappy ? Compression::Snappy : Compression::Lzo;
    const auto encryptSize = detail::ReadU32(block, 4);
    const auto compressedSize = detail::ReadU32(block, 8);
    const auto realSize = detail::ReadU32(block, 12);
    const auto decompress = [&](std::span<const std::byte> compressed) {
        return snappy ? SnappyDecompress(compressed, realSize) : LzoDecompress(compressed, realSize);
    };

    if (encryptSize == 0)
    {
        if (20 + std::size_t{ compressedSize } > block.size())
            throw std::runtime_error("proto block is truncated");
        return decompress(block.subspan(20, compressedSize));
    }

    if (16 + std::size_t{ encryptSize } > block.size() || std::size_t{ compressedSize } + 4 > encryptSize)
        throw std::runtime_error("proto block is truncated");
    std::vector<std::byte> plain(block.begin() + 16, block.begin() + 16 + encryptSize);
    TeaDecrypt(plain, key);
    if (detail::ReadU32(plain, 0) != fourcc)
        throw std::runtime_error("wrong proto key");
    return decompress(std::span<const std::byte>(plain).subspan(4, compressedSize));
}

inline std::vector<std::byte> WriteItemProto(const ProtoPayload& payload, const TeaKey& key)
{
    const auto block = PackBlock(payload.data, key, payload.compression);
    std::vector<std::byte> file;
    detail::AppendU32(file, kItemFourCC);
    detail::AppendU32(file, 1);
    detail::AppendU32(file, payload.stride);
    detail::AppendU32(file, payload.count);
    detail::AppendU32(file, static_cast<std::uint32_t>(block.size()));
    file.insert(file.end(), block.begin(), block.end());
    return file;
}

inline ProtoPayload ReadItemProto(std::span<const std::byte> file, const TeaKey& key)
{
    if (detail::ReadU32(file, 0) != kItemFourCC)
        throw std::runtime_error("not an item_proto (MIPX) file");
    ProtoPayload payload;
    payload.stride = detail::ReadU32(file, 8);
    payload.count = detail::ReadU32(file, 12);
    const auto size = detail::ReadU32(file, 16);
    if (20 + std::size_t{ size } > file.size())
        throw std::runtime_error("item_proto is truncated");
    // The block header's size is checked before anything is allocated or decompressed.
    if (detail::ReadU32(file, 20 + 12) != std::uint64_t{ payload.stride } * payload.count)
        throw std::runtime_error("item_proto size does not match stride x count");
    payload.data = UnpackBlock(file.subspan(20, size), key, &payload.compression);
    if (payload.data.size() != std::size_t{ payload.stride } * payload.count)
        throw std::runtime_error("item_proto size does not match stride x count");
    return payload;
}

inline std::vector<std::byte> WriteMobProto(const ProtoPayload& payload, const TeaKey& key)
{
    const auto block = PackBlock(payload.data, key, payload.compression);
    std::vector<std::byte> file;
    detail::AppendU32(file, kMobFourCC);
    detail::AppendU32(file, payload.count);
    detail::AppendU32(file, static_cast<std::uint32_t>(block.size()));
    file.insert(file.end(), block.begin(), block.end());
    return file;
}

inline ProtoPayload ReadMobProto(std::span<const std::byte> file, const TeaKey& key)
{
    if (detail::ReadU32(file, 0) != kMobFourCC)
        throw std::runtime_error("not a mob_proto (MMPT) file");
    ProtoPayload payload;
    payload.count = detail::ReadU32(file, 4);
    const auto size = detail::ReadU32(file, 8);
    if (12 + std::size_t{ size } > file.size())
        throw std::runtime_error("mob_proto is truncated");
    const auto realSize = detail::ReadU32(file, 12 + 12);
    if (payload.count == 0 ? realSize != 0 : realSize % payload.count != 0)
        throw std::runtime_error("mob_proto size is not a multiple of its row count");
    payload.data = UnpackBlock(file.subspan(12, size), key, &payload.compression);
    // An empty mob_proto has no rows to tell its record size.
    payload.stride = payload.count ? static_cast<std::uint32_t>(payload.data.size() / payload.count) : 0;
    return payload;
}

}
