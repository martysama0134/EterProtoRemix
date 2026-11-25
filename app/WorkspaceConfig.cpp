#include "WorkspaceConfig.h"

#include "Config.h"
#include "JsonWriter.h"

#include <eterproto/File.h>
#include <eterproto/Json.h>

#include <system_error>

namespace eterproto::app {

void SetWorkspaceSchema(const std::filesystem::path& file, std::string_view ref)
{
    const auto name = PathToUtf8(file);
    auto document = Json::Parse("{}");
    std::error_code ec;
    if (std::filesystem::exists(file, ec))
    {
        // Replacing the file would succeed even when it is read-only; respect the attribute.
        if ((std::filesystem::status(file, ec).permissions() & std::filesystem::perms::owner_write) == std::filesystem::perms::none)
            throw ConfigError(name + " is read-only");
        const auto text = ReadFile(file);
        if (!text)
            throw ConfigError("cannot read " + name);
        try
        {
            document = Json::Parse(*text);
        }
        catch (const JsonError& error)
        {
            throw ConfigError(name + ": " + error.what() + "; fix it before switching profiles");
        }
        if (!document.IsObject())
            throw ConfigError(name + ": expected an object");
    }
    document = Json::Merge(document, Json::Parse("{\"schema\": " + JsonQuote(ref) + "}"));

    JsonWriter json;
    WriteJsonValue(json, document);
    // Write next to it, then replace: a failure leaves the old file whole.
    auto temp = file;
    temp += L".tmp";
    if (!WriteFile(temp, json.Text() + "\n"))
        throw ConfigError("cannot write " + PathToUtf8(temp));
    std::filesystem::rename(temp, file, ec);
    if (ec)
    {
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        throw ConfigError("cannot write " + name + ": " + ec.message());
    }
}

}
