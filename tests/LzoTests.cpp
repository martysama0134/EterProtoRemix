#include <doctest/doctest.h>
#include <eterproto/Lzo.h>

#include <cstdint>
#include <string>
#include <vector>

namespace {

std::vector<std::byte> Bytes(std::initializer_list<int> values)
{
    std::vector<std::byte> bytes;
    for (const auto v : values)
        bytes.push_back(static_cast<std::byte>(v));
    return bytes;
}

// Runs of a few symbols with far repeats, so the stream uses every match kind (offsets past 16K included).
std::vector<std::byte> Mixed(std::size_t size)
{
    std::vector<std::byte> bytes(size);
    std::uint32_t state = 12345;
    for (std::size_t i = 0; i < size; ++i)
    {
        state = state * 1103515245u + 12345u;
        bytes[i] = i >= 20000 && (state >> 16) % 4 != 0 ? bytes[i - 20000] : static_cast<std::byte>((state >> 16) % 5);
    }
    return bytes;
}

}

TEST_CASE("LZO round trips any size")
{
    for (const std::size_t size : { 1, 2, 3, 4, 15, 16, 17, 255, 4096, 49152, 70000, 300000 })
    {
        CAPTURE(size);
        const auto raw = Mixed(size);
        CHECK(eterproto::LzoDecompress(eterproto::LzoCompress(raw), size) == raw);
    }
}

TEST_CASE("LZO compresses no bytes to the bare end marker")
{
    // lzokay writes 11 11 00 00 here, which liblzo's fast decoder (the clients') misreads.
    CHECK(eterproto::LzoCompress({}) == Bytes({ 0x11, 0x00, 0x00 }));
    CHECK(eterproto::LzoDecompress(Bytes({ 0x11, 0x00, 0x00 }), 0).empty());
}

TEST_CASE("LZO rejects a stream that does not decode to exactly the expected bytes")
{
    const auto raw = Mixed(5000);
    auto stream = eterproto::LzoCompress(raw);
    CHECK_THROWS_WITH(eterproto::LzoDecompress(stream, 4999), "corrupt lzo data");
    CHECK_THROWS_WITH(eterproto::LzoDecompress(stream, 5001), "corrupt lzo data");
    CHECK_THROWS_WITH(eterproto::LzoDecompress(std::span(stream).first(stream.size() - 1), 5000), "corrupt lzo data");
    stream.push_back(std::byte{ 0 });
    CHECK_THROWS_WITH(eterproto::LzoDecompress(stream, 5000), "corrupt lzo data");
}

TEST_CASE("LZO decodes a stream liblzo wrote differently")
{
    std::string text;
    for (int i = 0; i < 10; ++i)
        text += std::to_string(10 + i * 7) + "\tITEM_WEAPON\tWEAPON_SWORD\t" + std::to_string(i % 9) + "\t0\t" + std::to_string(i * 13 % 100) + "\n";
    // lzo1x_999 of text from liblzo 2.10 (1.1.0 to 1.5.6); lzokay encodes these 348 bytes another way.
    const auto stream = Bytes({
        0x20, 0x31, 0x30, 0x09, 0x49, 0x54, 0x45, 0x4D, 0x5F, 0x57, 0x45, 0x41, 0x50, 0x4F, 0x4E, 0x09,
        0xB8, 0x00, 0x05, 0x5F, 0x53, 0x57, 0x4F, 0x52, 0x44, 0x09, 0x30, 0x67, 0x00, 0x0A, 0x31, 0x37,
        0x38, 0x85, 0x00, 0x31, 0x44, 0x04, 0x02, 0x31, 0x33, 0x0A, 0x32, 0x34, 0x38, 0x89, 0x00, 0x32,
        0x48, 0x04, 0x02, 0x32, 0x36, 0x0A, 0x33, 0x31, 0x38, 0x89, 0x00, 0x33, 0x4A, 0x04, 0x33, 0x39,
        0x09, 0x08, 0x38, 0x38, 0x89, 0x00, 0x34, 0x48, 0x04, 0x02, 0x35, 0x32, 0x0A, 0x34, 0x35, 0x38,
        0x89, 0x00, 0x35, 0x4B, 0x04, 0x36, 0x35, 0x0A, 0x04, 0x09, 0x38, 0x89, 0x00, 0x36, 0x4A, 0x04,
        0x37, 0x38, 0x09, 0x08, 0x39, 0x38, 0x89, 0x00, 0x37, 0x48, 0x04, 0x02, 0x39, 0x31, 0x0A, 0x36,
        0x36, 0x38, 0x89, 0x00, 0x38, 0x48, 0x04, 0x01, 0x34, 0x0A, 0x37, 0x33, 0x3C, 0xE3, 0x04, 0x31,
        0x37, 0x0A, 0x11, 0x00, 0x00,
    });
    REQUIRE(text.size() == 348);
    CHECK(eterproto::LzoCompress(std::as_bytes(std::span(text))) != stream);
    const auto decoded = eterproto::LzoDecompress(stream, text.size());
    CHECK(std::string(reinterpret_cast<const char*>(decoded.data()), decoded.size()) == text);
}
