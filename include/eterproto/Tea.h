#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace eterproto {

using TeaKey = std::array<std::uint32_t, 4>;

constexpr std::size_t TeaPadded(std::size_t size)
{
    return (size + 7) & ~std::size_t{ 7 };
}

namespace detail {

inline constexpr std::uint32_t kTeaDelta = 0x9E3779B9;
inline constexpr int kTeaRounds = 32;

template <class F>
void ForEachTeaBlock(std::span<std::byte> data, F&& fn)
{
    for (std::size_t offset = 0; offset + 8 <= data.size(); offset += 8)
    {
        std::uint32_t y = 0;
        std::uint32_t z = 0;
        std::memcpy(&y, data.data() + offset, 4);
        std::memcpy(&z, data.data() + offset + 4, 4);
        fn(y, z);
        std::memcpy(data.data() + offset, &y, 4);
        std::memcpy(data.data() + offset + 4, &z, 4);
    }
}

}

inline void TeaEncrypt(std::span<std::byte> data, const TeaKey& key)
{
    detail::ForEachTeaBlock(data, [&](std::uint32_t& y, std::uint32_t& z) {
        std::uint32_t sum = 0;
        for (int n = 0; n < detail::kTeaRounds; ++n)
        {
            y += ((z << 4 ^ z >> 5) + z) ^ (sum + key[sum & 3]);
            sum += detail::kTeaDelta;
            z += ((y << 4 ^ y >> 5) + y) ^ (sum + key[sum >> 11 & 3]);
        }
    });
}

inline void TeaDecrypt(std::span<std::byte> data, const TeaKey& key)
{
    detail::ForEachTeaBlock(data, [&](std::uint32_t& y, std::uint32_t& z) {
        std::uint32_t sum = detail::kTeaDelta * detail::kTeaRounds;
        for (int n = 0; n < detail::kTeaRounds; ++n)
        {
            z -= ((y << 4 ^ y >> 5) + y) ^ (sum + key[sum >> 11 & 3]);
            sum -= detail::kTeaDelta;
            y -= ((z << 4 ^ z >> 5) + z) ^ (sum + key[sum & 3]);
        }
    });
}

}
