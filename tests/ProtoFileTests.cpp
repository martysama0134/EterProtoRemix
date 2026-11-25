#include <doctest/doctest.h>
#include <eterproto/ProtoFile.h>

#include <cstring>
#include <vector>

namespace {

constexpr eterproto::TeaKey kKey{ 173217, 72619434, 408587239, 27973291 };
constexpr std::uint32_t kLegacyPlain[4]{ 0x01234567, 0x89ABCDEF, 0xDEADBEEF, 0x00C0FFEE };
constexpr std::uint32_t kLegacyCipher[4]{ 0x957AC844, 0x7002D279, 0xF5900AE5, 0x2C3FDCDE };

std::vector<std::byte> Sample(std::size_t size)
{
    std::vector<std::byte> bytes(size);
    for (std::size_t i = 0; i < size; ++i)
        bytes[i] = static_cast<std::byte>((i * 7) % 13);
    return bytes;
}

std::uint32_t U32(const std::vector<std::byte>& bytes, std::size_t offset)
{
    std::uint32_t value = 0;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

}

TEST_CASE("TEA matches the legacy implementation")
{
    std::vector<std::byte> data(sizeof(kLegacyPlain));
    std::memcpy(data.data(), kLegacyPlain, sizeof(kLegacyPlain));
    eterproto::TeaEncrypt(data, kKey);
    CHECK(std::memcmp(data.data(), kLegacyCipher, sizeof(kLegacyCipher)) == 0);
    eterproto::TeaDecrypt(data, kKey);
    CHECK(std::memcmp(data.data(), kLegacyPlain, sizeof(kLegacyPlain)) == 0);
}

TEST_CASE("A block has the legacy header, padding and trailing bytes")
{
    const auto raw = Sample(1000);
    const auto block = eterproto::PackBlock(raw, kKey);
    CHECK(U32(block, 0) == eterproto::FourCC('M', 'C', 'O', 'Z'));
    const auto encryptSize = U32(block, 4);
    const auto compressedSize = U32(block, 8);
    CHECK(U32(block, 12) == 1000);
    CHECK(encryptSize == eterproto::TeaPadded(compressedSize + 19));
    CHECK(block.size() == 16 + 4 + encryptSize);
    CHECK(U32(block, block.size() - 4) == 0);
    CHECK(eterproto::UnpackBlock(block, kKey) == raw);
}

TEST_CASE("A wrong key is rejected")
{
    const auto block = eterproto::PackBlock(Sample(64), kKey);
    CHECK_THROWS(eterproto::UnpackBlock(block, eterproto::TeaKey{ 1, 2, 3, 4 }));
}

TEST_CASE("Item and mob containers round trip")
{
    eterproto::ProtoPayload payload{ 4, 25, Sample(100) };
    const auto item = eterproto::WriteItemProto(payload, kKey);
    CHECK(U32(item, 0) == eterproto::FourCC('M', 'I', 'P', 'X'));
    CHECK(U32(item, 4) == 1);
    const auto readItem = eterproto::ReadItemProto(item, kKey);
    CHECK(readItem.count == 4);
    CHECK(readItem.stride == 25);
    CHECK(readItem.data == payload.data);

    const auto mob = eterproto::WriteMobProto(payload, kKey);
    CHECK(U32(mob, 0) == eterproto::FourCC('M', 'M', 'P', 'T'));
    const auto readMob = eterproto::ReadMobProto(mob, kKey);
    CHECK(readMob.count == 4);
    CHECK(readMob.stride == 25);
}

namespace {

std::uint64_t Fnv(const std::vector<std::byte>& bytes)
{
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto b : bytes)
        hash = (hash ^ static_cast<std::uint8_t>(b)) * 1099511628211ull;
    return hash;
}

// An unencrypted block (encryptSize 0): the compressed bytes sit at offset 20.
std::vector<std::byte> PlainBlock(std::uint32_t fourcc, const std::vector<std::byte>& compressed, std::uint32_t realSize)
{
    std::vector<std::byte> block(20 + compressed.size());
    const std::uint32_t header[4]{ fourcc, 0, static_cast<std::uint32_t>(compressed.size()), realSize };
    std::memcpy(block.data(), header, sizeof(header));
    std::memcpy(block.data() + 16, &fourcc, 4);
    std::copy(compressed.begin(), compressed.end(), block.begin() + 20);
    return block;
}

constexpr auto kSnappy = eterproto::Compression::Snappy;

}

TEST_CASE("LZO blocks are byte-identical to before")
{
    // Taken from the 1.1.0 code (liblzo); lzokay writes the same bytes for this sample.
    CHECK(Fnv(eterproto::PackBlock(Sample(1000), kKey)) == 11343030898828351685ull);

    CHECK(Fnv(eterproto::PackBlock(Sample(1000), kKey, eterproto::Compression::Lzo)) == Fnv(eterproto::PackBlock(Sample(1000), kKey)));
}

TEST_CASE("Snappy block round trips and pads to compressedSize + 4")
{
    for (const auto size : { 1, 7, 8, 9, 1000, 4096 })
    {
        CAPTURE(size);
        const auto raw = Sample(static_cast<std::size_t>(size));
        const auto block = eterproto::PackBlock(raw, kKey, kSnappy);
        CHECK(U32(block, 0) == eterproto::kSnappyFourCC);
        const auto encryptSize = U32(block, 4);
        CHECK(encryptSize == eterproto::TeaPadded(U32(block, 8) + 4));
        CHECK(block.size() == 16 + 4 + encryptSize);
        CHECK(U32(block, 12) == static_cast<std::uint32_t>(size));
        auto found = eterproto::Compression::Lzo;
        CHECK(eterproto::UnpackBlock(block, kKey, &found) == raw);
        CHECK(found == kSnappy);
    }
}

TEST_CASE("Unknown block fourcc is named")
{
    auto block = eterproto::PackBlock(Sample(64), kKey);
    const auto bad = eterproto::FourCC('A', 'B', 'C', 'D');
    std::memcpy(block.data(), &bad, 4);
    CHECK_THROWS_WITH(eterproto::UnpackBlock(block, kKey), "unknown block compression 'ABCD'");
}

TEST_CASE("Snappy length prefix must equal realSize")
{
    const auto raw = Sample(300);
    const auto compressed = eterproto::SnappyCompress(raw);
    CHECK(eterproto::UnpackBlock(PlainBlock(eterproto::kSnappyFourCC, compressed, 300), kKey) == raw);
    for (const std::uint32_t declared : { 299u, 301u, 0u })
        CHECK_THROWS_WITH(eterproto::UnpackBlock(PlainBlock(eterproto::kSnappyFourCC, compressed, declared), kKey),
            "Snappy length does not match the block size");
}

TEST_CASE("Corrupt Snappy streams are errors")
{
    auto compressed = eterproto::SnappyCompress(Sample(300));
    compressed.resize(compressed.size() / 2);
    CHECK_THROWS_WITH(eterproto::UnpackBlock(PlainBlock(eterproto::kSnappyFourCC, compressed, 300), kKey), doctest::Contains("Snappy"));
    const std::vector<std::byte> garbage{ std::byte{ 0xFF }, std::byte{ 0xFF }, std::byte{ 0xFF }, std::byte{ 0xFF }, std::byte{ 0xFF }, std::byte{ 0xFF } };
    CHECK_THROWS(eterproto::UnpackBlock(PlainBlock(eterproto::kSnappyFourCC, garbage, 300), kKey));
}

TEST_CASE("encryptSize too small for compressedSize is truncated")
{
    auto block = eterproto::PackBlock(Sample(1000), kKey, kSnappy);
    const auto compressed = U32(block, 8);
    const std::uint32_t tooSmall = compressed;
    std::memcpy(block.data() + 4, &tooSmall, 4);
    CHECK_THROWS_WITH(eterproto::UnpackBlock(block, kKey), "proto block is truncated");
}

TEST_CASE("Empty payload writes and reads with Snappy")
{
    eterproto::ProtoPayload payload{ 0, 25, {}, kSnappy };
    const auto read = eterproto::ReadItemProto(eterproto::WriteItemProto(payload, kKey), kKey);
    CHECK(read.count == 0);
    CHECK(read.data.empty());
    CHECK(read.compression == kSnappy);
}

TEST_CASE("Item and mob files report the compression they were read with")
{
    for (const auto compression : { eterproto::Compression::Lzo, kSnappy })
    {
        eterproto::ProtoPayload payload{ 4, 25, Sample(100), compression };
        CHECK(eterproto::ReadItemProto(eterproto::WriteItemProto(payload, kKey), kKey).compression == compression);
        const auto mob = eterproto::ReadMobProto(eterproto::WriteMobProto(payload, kKey), kKey);
        CHECK(mob.compression == compression);
        CHECK(mob.data == payload.data);
    }
}

TEST_CASE("Truncated files and size mismatches are errors")
{
    eterproto::ProtoPayload payload{ 4, 25, Sample(100) };
    auto item = eterproto::WriteItemProto(payload, kKey);
    item.resize(item.size() / 2);
    CHECK_THROWS(eterproto::ReadItemProto(item, kKey));

    eterproto::ProtoPayload odd{ 3, 0, Sample(100) };
    const auto mob = eterproto::WriteMobProto(odd, kKey);
    CHECK_THROWS(eterproto::ReadMobProto(mob, kKey));
}

TEST_CASE("An empty mob_proto writes and reads back with either compression")
{
    for (const auto compression : { eterproto::Compression::Lzo, eterproto::Compression::Snappy })
    {
        eterproto::ProtoPayload payload{ 0, 0, {}, compression };
        const auto read = eterproto::ReadMobProto(eterproto::WriteMobProto(payload, kKey), kKey);
        CHECK(read.count == 0);
        CHECK(read.data.empty());
    }
}

TEST_CASE("An item block whose size disagrees with stride x count is refused before decompressing")
{
    // Header: 1 row of 25 bytes, but the block says 1000 (and holds no valid stream): no allocation, no decompression.
    const auto block = PlainBlock(eterproto::kSnappyFourCC, std::vector<std::byte>(8, std::byte{ 0xE8 }), 1000);
    std::vector<std::byte> file(20);
    const std::uint32_t header[5]{ eterproto::FourCC('M', 'I', 'P', 'X'), 1, 25, 1, static_cast<std::uint32_t>(block.size()) };
    std::memcpy(file.data(), header, sizeof(header));
    file.insert(file.end(), block.begin(), block.end());
    CHECK_THROWS_WITH(eterproto::ReadItemProto(file, kKey), "item_proto size does not match stride x count");
}
