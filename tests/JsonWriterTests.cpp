#include <doctest/doctest.h>

#include "JsonWriter.h"

#include <cstdint>

using eterproto::app::JsonQuote;
using eterproto::app::JsonWriter;

TEST_CASE("JsonWriter pretty prints nested objects and arrays")
{
    JsonWriter json;
    json.Object();
    json.Key("command").Value("check");
    json.Key("exit").Value(2);
    json.Key("ok").Value(false);
    json.Key("big").Value(std::uint64_t{ 18446744073709551615u });
    json.Key("protos").Array();
    json.Object().Key("proto").Value("item").Key("issues").Array().End().Key("written").Object().End().End();
    json.Value(-5);
    json.End();
    json.End();
    CHECK(json.Text() ==
        "{\n"
        "  \"command\": \"check\",\n"
        "  \"exit\": 2,\n"
        "  \"ok\": false,\n"
        "  \"big\": 18446744073709551615,\n"
        "  \"protos\": [\n"
        "    {\n"
        "      \"proto\": \"item\",\n"
        "      \"issues\": [],\n"
        "      \"written\": {}\n"
        "    },\n"
        "    -5\n"
        "  ]\n"
        "}");
}

TEST_CASE("JsonQuote escapes and keeps the result valid UTF-8")
{
    CHECK(JsonQuote("a\"b\\c") == "\"a\\\"b\\\\c\"");
    CHECK(JsonQuote("tab\tnl\ncr\r\x01") == "\"tab\\tnl\\ncr\\r\\u0001\"");
    // Valid UTF-8 passes through.
    CHECK(JsonQuote("\xED\x94\x84\xEB\xA1\x9C") == "\"\xED\x94\x84\xEB\xA1\x9C\"");
    // CP949 bytes are not UTF-8: each byte becomes the code point of the same value.
    CHECK(JsonQuote("\xB0\xA1x") == "\"\\u00b0\\u00a1x\"");
    // Truncated, overlong and surrogate sequences are bytes too.
    CHECK(JsonQuote("\xE4\xB8") == "\"\\u00e4\\u00b8\"");
    CHECK(JsonQuote("\xC0\xAF") == "\"\\u00c0\\u00af\"");
    CHECK(JsonQuote("\xED\xA0\x80") == "\"\\u00ed\\u00a0\\u0080\"");
}
