#pragma once

#include "Model.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace eterproto {

static_assert(std::endian::native == std::endian::little, "proto binaries are little-endian");

struct LeafBinding
{
    const Leaf* main = nullptr;
    const Leaf* range = nullptr;
};

using LayoutBinding = std::vector<LeafBinding>;

inline LayoutBinding Bind(const Proto& proto, const Layout& layout)
{
    LayoutBinding binding(proto.columns.size());
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
    {
        const auto& column = proto.columns[i];
        binding[i].main = layout.Find(column.field);
        if (column.kind == Kind::VnumRange)
            binding[i].range = layout.Find(column.range);
    }
    return binding;
}

inline bool IsSignedScalar(Scalar scalar)
{
    return scalar == Scalar::I8 || scalar == Scalar::I16 || scalar == Scalar::I32 || scalar == Scalar::I64;
}

inline bool FitsWidth(std::int64_t value, std::size_t size)
{
    if (size >= 8)
        return true;
    const auto bits = static_cast<int>(size * 8);
    return value >= -(std::int64_t{ 1 } << (bits - 1)) && value <= (std::int64_t{ 1 } << bits) - 1;
}

// Flags are bit sets: all 64 bits are value bits, so a set bit 63 is not a negative number.
inline bool FitsUnsigned(std::uint64_t value, std::size_t size)
{
    return size >= 8 || value >> (size * 8) == 0;
}

inline std::int64_t LoadInteger(std::span<const std::byte> record, const Leaf& leaf)
{
    std::uint64_t raw = 0;
    std::memcpy(&raw, record.data() + leaf.offset, leaf.size);
    if (IsSignedScalar(leaf.scalar) && leaf.size < 8)
    {
        const auto shift = static_cast<int>(64 - leaf.size * 8);
        return static_cast<std::int64_t>(raw << shift) >> shift;
    }
    return static_cast<std::int64_t>(raw);
}

inline void StoreInteger(std::span<std::byte> record, const Leaf& leaf, std::int64_t value)
{
    const auto raw = static_cast<std::uint64_t>(value);
    std::memcpy(record.data() + leaf.offset, &raw, leaf.size);
}

inline void StoreChecked(std::span<std::byte> record, const Leaf& leaf, std::int64_t value, Context& ctx, bool bits = false)
{
    if (bits ? !FitsUnsigned(static_cast<std::uint64_t>(value), leaf.size) : !FitsWidth(value, leaf.size))
        ctx.Fail(std::to_string(value), "value does not fit the " + std::to_string(leaf.size * 8) + "-bit field");
    StoreInteger(record, leaf, value);
}

inline float LoadReal(std::span<const std::byte> record, const Leaf& leaf)
{
    if (leaf.scalar == Scalar::F32)
    {
        float value = 0;
        std::memcpy(&value, record.data() + leaf.offset, sizeof(value));
        return value;
    }
    double value = 0;
    std::memcpy(&value, record.data() + leaf.offset, sizeof(value));
    return static_cast<float>(value);
}

inline void StoreReal(std::span<std::byte> record, const Leaf& leaf, float value)
{
    if (leaf.scalar == Scalar::F32)
    {
        std::memcpy(record.data() + leaf.offset, &value, sizeof(value));
        return;
    }
    const double wide = value;
    std::memcpy(record.data() + leaf.offset, &wide, sizeof(wide));
}

inline void DecodeRecord(const Proto& proto, const LayoutBinding& binding, std::span<const std::byte> record, Row& row)
{
    row.assign(proto.columns.size(), Value{});
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
    {
        const auto& bound = binding[i];
        if (bound.main)
        {
            const auto& leaf = *bound.main;
            switch (leaf.scalar)
            {
            case Scalar::Char:
            {
                const auto* const text = reinterpret_cast<const char*>(record.data() + leaf.offset);
                row[i].text.assign(text, std::find(text, text + leaf.size, '\0'));
                break;
            }
            case Scalar::F32:
            case Scalar::F64:
                row[i].real = LoadReal(record, leaf);
                break;
            default:
                row[i].number = LoadInteger(record, leaf);
                break;
            }
        }
        if (bound.range)
            row[i].extra = LoadInteger(record, *bound.range);
    }
}

inline void EncodeRecord(const Proto& proto, const LayoutBinding& binding, const Row& row, std::span<std::byte> record, Context& ctx)
{
    std::fill(record.begin(), record.end(), std::byte{ 0 });
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
    {
        const auto& bound = binding[i];
        if (!bound.main && !bound.range)
            continue;
        ctx.column = proto.columns[i].Name();
        if (bound.main)
        {
            const auto& leaf = *bound.main;
            switch (leaf.scalar)
            {
            case Scalar::Char:
            {
                const auto& text = row[i].text;
                const auto room = proto.binary && proto.binary->fullText ? leaf.size : leaf.size - 1;
                const auto length = std::min(text.size(), room);
                if (length < text.size())
                    ctx.Warn(text, "text cut to " + std::to_string(room) + " bytes");
                std::memcpy(record.data() + leaf.offset, text.data(), length);
                break;
            }
            case Scalar::F32:
            case Scalar::F64:
                StoreReal(record, leaf, row[i].real);
                break;
            default:
                StoreChecked(record, leaf, row[i].number, ctx, proto.columns[i].kind == Kind::Flags);
                break;
            }
        }
        if (bound.range)
            StoreChecked(record, *bound.range, row[i].extra, ctx);
        if (ctx.Stopped())
            break;
    }
    ctx.column = {};
}

}
