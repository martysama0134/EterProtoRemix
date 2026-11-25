#include <doctest/doctest.h>
#include <eterproto/Json.h>

using eterproto::Json;
using eterproto::JsonError;

TEST_CASE("Objects keep member order and Find looks members up")
{
    const auto json = Json::Parse(R"({ "b": 1, "a": [true, false, null], "c": { "d": "x" } })");
    REQUIRE(json.IsObject());
    REQUIRE(json.Members().size() == 3);
    CHECK(json.Members()[0].first == "b");
    CHECK(json.Members()[1].first == "a");
    CHECK(json.Find("b")->Integer() == 1);
    CHECK(json.Find("a")->Items()[0].Bool());
    CHECK(json.Find("a")->Items()[2].IsNull());
    CHECK(json.Find("c")->Find("d")->String() == "x");
    CHECK(json.Find("missing") == nullptr);
}

TEST_CASE("Numbers are integers when they fit, reals otherwise")
{
    const auto json = Json::Parse("[0, -7, 4294967295, 1.5, 2e3, 99999999999999999999]");
    const auto& items = json.Items();
    CHECK(items[0].IsInteger());
    CHECK(items[1].Integer() == -7);
    CHECK(items[2].Integer() == 4294967295LL);
    CHECK(items[3].GetType() == Json::Type::Real);
    CHECK(items[3].Number() == doctest::Approx(1.5));
    CHECK(items[4].Number() == doctest::Approx(2000.0));
    CHECK(items[5].GetType() == Json::Type::Real);
    CHECK(items[1].Number() == doctest::Approx(-7.0));
}

TEST_CASE("String escapes decode, including surrogate pairs")
{
    const auto json = Json::Parse(R"(["a\"b\\c\/d\n\t", "\u00e9", "\uD83D\uDE00"])");
    CHECK(json.Items()[0].String() == "a\"b\\c/d\n\t");
    CHECK(json.Items()[1].String() == "\xC3\xA9");
    CHECK(json.Items()[2].String() == "\xF0\x9F\x98\x80");
}

TEST_CASE("Errors carry line and column")
{
    CHECK_THROWS_WITH_AS(Json::Parse(R"({"a":1,"a":2})"), "line 1 col 8: duplicate key \"a\"", JsonError);
    CHECK_THROWS_WITH_AS(Json::Parse("[1,]"), "line 1 col 4: unexpected character ']'", JsonError);
    CHECK_THROWS_WITH_AS(Json::Parse("{\n  \"a\": tru\n}"), "line 2 col 8: unexpected character 't'", JsonError);
    CHECK_THROWS_WITH_AS(Json::Parse("[1] 2"), "line 1 col 5: unexpected text after the document", JsonError);
    CHECK_THROWS_AS(Json::Parse("\"open"), JsonError);
    CHECK_THROWS_AS(Json::Parse("\"a\tb\""), JsonError);
    CHECK_THROWS_AS(Json::Parse(R"("\uD83D")"), JsonError);
    CHECK_THROWS_AS(Json::Parse(""), JsonError);
}

TEST_CASE("Wrong-type access throws instead of returning defaults")
{
    const auto json = Json::Parse(R"({ "n": 1 })");
    CHECK_THROWS_WITH_AS(json.Find("n")->String(), "expected a string", JsonError);
    CHECK_THROWS_AS(json.Items(), JsonError);
}

TEST_CASE("Deep nesting is rejected")
{
    CHECK_THROWS_AS(Json::Parse(std::string(100, '[') + std::string(100, ']')), JsonError);
    CHECK_NOTHROW(Json::Parse(std::string(60, '[') + std::string(60, ']')));
}

TEST_CASE("A UTF-8 byte order mark at the start is skipped")
{
    const auto json = Json::Parse("\xEF\xBB\xBF{ \"a\": 1 }");
    CHECK(json.Find("a")->Integer() == 1);
    CHECK_THROWS_AS(Json::Parse("{ \"a\": \xEF\xBB\xBF 1 }"), JsonError);
}

TEST_CASE("Merge combines objects, replaces arrays and scalars, null deletes")
{
    const auto base = eterproto::Json::Parse(R"({"a": {"x": 1, "y": [1, 2]}, "b": 2, "gone": {"k": 1}})");
    const auto patch = eterproto::Json::Parse(R"({"a": {"y": [3], "z": true}, "b": "two", "gone": null})");
    const auto merged = eterproto::Json::Merge(base, patch);
    CHECK(merged.Find("a")->Find("x")->Integer() == 1);
    REQUIRE(merged.Find("a")->Find("y")->Items().size() == 1);
    CHECK(merged.Find("a")->Find("y")->Items()[0].Integer() == 3);
    CHECK(merged.Find("a")->Find("z")->Bool());
    CHECK(merged.Find("b")->String() == "two");
    CHECK_FALSE(merged.Find("gone"));
    // A non-object patch replaces the whole value.
    CHECK(eterproto::Json::Merge(base, eterproto::Json::Parse("[1]")).IsArray());
}

TEST_CASE("Merge keeps the base key order and appends new keys")
{
    const auto merged = eterproto::Json::Merge(eterproto::Json::Parse(R"({"c": 1, "a": 2, "b": 3})"), eterproto::Json::Parse(R"({"d": 4, "a": 5})"));
    const auto& members = merged.Members();
    REQUIRE(members.size() == 4);
    CHECK(members[0].first == "c");
    CHECK(members[1].first == "a");
    CHECK(members[1].second.Integer() == 5);
    CHECK(members[2].first == "b");
    CHECK(members[3].first == "d");
}

TEST_CASE("Merge drops nulls that have nothing to clear")
{
    const auto merged = eterproto::Json::Merge(eterproto::Json::Parse("{}"), eterproto::Json::Parse(R"({"a": {"b": null, "c": 1}, "d": null})"));
    CHECK_FALSE(merged.Find("d"));
    REQUIRE(merged.Find("a"));
    CHECK_FALSE(merged.Find("a")->Find("b"));
    CHECK(merged.Find("a")->Find("c")->Integer() == 1);
}
