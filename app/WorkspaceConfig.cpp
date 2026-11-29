#include "WorkspaceConfig.h"

#include "Config.h"
#include "JsonWriter.h"

#include <eterproto/File.h>
#include <eterproto/Json.h>

#include <optional>
#include <system_error>

namespace eterproto::app {

namespace {

// The workspace eterproto.json as JSON; nullopt when there is no file. Throws ConfigError when it can't be used.
std::optional<Json> ReadWorkspaceConfig(const std::filesystem::path& file, std::string_view fixHint)
{
    const auto name = PathToUtf8(file);
    std::error_code ec;
    if (!std::filesystem::exists(file, ec))
        return std::nullopt;
    // Replacing the file would succeed even when it is read-only; respect the attribute.
    if ((std::filesystem::status(file, ec).permissions() & std::filesystem::perms::owner_write) == std::filesystem::perms::none)
        throw ConfigError(name + " is read-only");
    const auto text = ReadFile(file);
    if (!text)
        throw ConfigError("cannot read " + name);
    Json document;
    try
    {
        document = Json::Parse(*text);
    }
    catch (const JsonError& error)
    {
        throw ConfigError(name + ": " + error.what() + "; fix it before " + std::string(fixHint));
    }
    if (!document.IsObject())
        throw ConfigError(name + ": expected an object");
    return document;
}

void WriteWorkspaceConfig(const std::filesystem::path& file, const Json& document)
{
    JsonWriter json;
    WriteJsonValue(json, document);
    // Write next to it, then replace: a failure leaves the old file whole.
    auto temp = file;
    temp += L".tmp";
    if (!WriteFile(temp, json.Text() + "\n"))
        throw ConfigError("cannot write " + PathToUtf8(temp));
    std::error_code ec;
    std::filesystem::rename(temp, file, ec);
    if (ec)
    {
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        throw ConfigError("cannot write " + PathToUtf8(file) + ": " + ec.message());
    }
}

}

void SetWorkspaceSchema(const std::filesystem::path& file, std::string_view ref)
{
    auto document = ReadWorkspaceConfig(file, "switching profiles").value_or(Json::Parse("{}"));
    document = Json::Merge(document, Json::Parse("{\"schema\": " + JsonQuote(ref) + "}"));
    WriteWorkspaceConfig(file, document);
}

bool AddWorkspaceCountry(const std::filesystem::path& file, std::string_view folder)
{
    const auto document = ReadWorkspaceConfig(file, "adding a language");
    if (!document)
        return false;
    const auto* const countries = document->Find("countries");
    if (!countries || !countries->IsArray())
        return false;
    std::string list = "[";
    for (const auto& item : countries->Items())
    {
        if (item.IsString() && item.String() == folder)
            return false;
        JsonWriter one;
        WriteJsonValue(one, item);
        list += one.Text() + ", ";
    }
    list += JsonQuote(folder) + "]";
    // Arrays replace on merge: the list with the new folder at its end, every other key in its place.
    WriteWorkspaceConfig(file, Json::Merge(*document, Json::Parse("{\"countries\": " + list + "}")));
    return true;
}

}
