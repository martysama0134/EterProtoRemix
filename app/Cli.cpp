#include "Cli.h"
#include "Config.h"
#include "Countries.h"

#include <utility>

namespace eterproto::app {
namespace {

std::optional<Format> FormatOf(std::string_view text)
{
    if (text == "txt")
        return Format::Text;
    if (text == "sql")
        return Format::Sql;
    if (text == "bin")
        return Format::Bin;
    return std::nullopt;
}

std::optional<Command> CommandOf(std::string_view text)
{
    if (text == "pack")
        return Command::Pack;
    if (text == "unpack")
        return Command::Unpack;
    if (text == "convert")
        return Command::Convert;
    if (text == "check")
        return Command::Check;
    if (text == "diff")
        return Command::Diff;
    if (text == "sql")
        return Command::Sql;
    if (text == "gen")
        return Command::Gen;
    if (text == "lint")
        return Command::Lint;
    if (text == "profiles")
        return Command::Profiles;
    if (text == "migrate")
        return Command::Migrate;
    if (text == "import")
        return Command::Import;
    if (text == "update")
        return Command::Update;
    if (text == "help" || text == "-h" || text == "--help")
        return Command::Help;
    if (text == "version" || text == "--version")
        return Command::Version;
    if (text == "install-skill" || text == "--install-skill")
        return Command::InstallSkill;
    if (text == "uninstall-skill" || text == "--uninstall-skill")
        return Command::UninstallSkill;
    return std::nullopt;
}

ParseResult Fail(std::string message)
{
    return { {}, std::move(message) };
}

}

bool CountryModeAllowed(const Options& options)
{
    const auto txtBin = [&](Format from, Format to) { return options.from == from && options.to == to; };
    switch (options.command)
    {
    case Command::Pack:
        return options.from == Format::Text;
    case Command::Unpack:
        return options.to == Format::Text;
    case Command::Check:
        return options.from == Format::Text;
    case Command::Convert:
        return txtBin(Format::Text, Format::Bin) || txtBin(Format::Bin, Format::Text);
    case Command::Update:
        return true;
    default:
        return false;
    }
}

std::string_view Usage()
{
    return
        "eterproto-cli <command> [target] [options]\n"
        "\n"
        "  pack     <proto|all>                txt|sql -> binary        --from txt (default) | sql\n"
        "  unpack   <proto|all>                binary -> txt|sql        --to txt (default) | sql, --apply runs the SQL\n"
        "  convert  <proto|all>                any -> any               --from FMT --to FMT (txt, sql, bin)\n"
        "  check    <proto|all>                parse and report only    --from txt (default) | sql | bin\n"
        "  diff     <proto|all> <dirA> <dirB>  compare two folders      --as bin (default) | txt\n"
        "  sql      create|alter <proto|all>   print CREATE TABLE, or ALTER TABLE for SET/ENUM columns\n"
        "  gen      <proto> --struct NAME --bind TYPE --out FILE [--namespace NS] [--include PATH]\n"
        "  lint                                check the schema and print a summary\n"
        "  import   dumpproto <file>           print DumpProto.json tables as a schema \"tokens\" section\n"
        "  update   \"<statement>\"              UPDATE <proto> SET <col> = <expr> [, ...] [WHERE <cond>] on the txt files\n"
        "                                      --dry-run shows the changes only, --no-backup skips the .bak copy\n"
        "  version                             print the version (also --version)\n"
        "  install-skill   [global|local]      add the AI agent skill to %USERPROFILE% (local: this folder):\n"
        "                                      .agents (Codex, Gemini CLI, Copilot, Cursor...), plus .claude, .cline,\n"
        "                                      .kiro and .junie when they exist\n"
        "  uninstall-skill [global|local]      remove it again\n"
        "  profiles                            list the profiles (schemas) this folder can use; * marks the active one\n"
        "  migrate  <proto|all> --to-profile NAME  rewrite the txt for another profile (columns by field, tokens by name)\n"
        "                                      keeps a .bak copy, --dry-run shows what would change, --out DIR\n"
        "\n"
        "  --schema NAME   profile name or schema file (default: \"schema\" in eterproto.json, else r156)\n"
        "  --config FILE   one more settings file on top of %USERPROFILE%, the exe folder, here and --in\n"
        "  --in DIR        input folder (default .)\n"
        "  --out DIR       output folder (default .; migrate: the --in folder)\n"
        "  --lenient       report bad cells as issues and keep going\n"
        "  --allow-empty   pack, unpack, convert: write a file with no rows instead of refusing\n"
        "  --write-struct PROTO=STRUCT  write that readable layout instead of the profile default (repeatable)\n"
        "  --compress lzo|snappy        block compression of the binaries written\n"
        "  --countries [LIST]  every country folder (or LIST: de,it) gets its own binary / names file: pack, unpack, check\n"
        "  --country CC        work on one country's names (check, update, convert, pack, unpack)\n"
        "  --no-countries      ignore \"countries\" in eterproto.json for this run\n"
        "  --base CC           unpack --countries: the country whose values the shared txt gets (default: most rows)\n"
        "  --names-base CC     unpack --countries: the country copied to the root names file (default: en)\n"
        "  --json          print the result as one JSON object (check, pack, unpack, convert, diff, update,\n"
        "                  migrate, lint, profiles, version)\n";
}

std::string VersionLine()
{
    return std::string("eterproto-cli ") + ETERPROTO_VERSION + "\nby " + ETERPROTO_AUTHOR + " - " + ETERPROTO_URL + "\n";
}

ParseResult ParseArgs(std::span<const std::string_view> args)
{
    if (args.empty())
        return {};
    const auto command = CommandOf(args[0]);
    if (!command)
        return Fail("unknown command \"" + std::string(args[0]) + "\"");
    if (*command == Command::Help)
        return {};
    if (*command == Command::Version)
    {
        if (args.size() > 2 || (args.size() == 2 && args[1] != "--json"))
            return Fail("version takes only --json");
        ParseResult result;
        result.options.command = Command::Version;
        result.options.json = args.size() == 2;
        return result;
    }
    if (*command == Command::InstallSkill || *command == Command::UninstallSkill)
    {
        const auto name = *command == Command::InstallSkill ? "install-skill" : "uninstall-skill";
        const auto scope = args.size() > 1 ? args[1] : std::string_view("global");
        if (args.size() > 2 || (scope != "global" && scope != "local"))
            return Fail(std::string(name) + " takes global or local");
        ParseResult result;
        result.options.command = *command;
        result.options.localSkill = scope == "local";
        return result;
    }

    ParseResult result;
    auto& options = result.options;
    options.command = *command;
    std::size_t index = 1;
    const auto positional = [&]() -> std::optional<std::string_view> {
        if (index >= args.size() || args[index].starts_with("--"))
            return std::nullopt;
        return args[index++];
    };

    switch (options.command)
    {
    case Command::Lint:
    case Command::Profiles:
        break;
    case Command::Import:
    {
        const auto kind = positional();
        const auto file = kind && *kind == "dumpproto" ? positional() : std::nullopt;
        if (!file)
            return Fail("import needs: import dumpproto <file>");
        options.other = PathFromUtf8(std::string(*file));
        break;
    }
    case Command::Update:
    {
        const auto statement = positional();
        if (!statement)
            return Fail("update needs a statement");
        options.statement = std::string(*statement);
        break;
    }
    case Command::Sql:
    {
        const auto mode = positional();
        if (!mode || (*mode != "create" && *mode != "alter"))
            return Fail("sql needs create or alter");
        options.alter = *mode == "alter";
        const auto target = positional();
        if (!target)
            return Fail("missing target: a proto name or all");
        options.target = std::string(*target);
        break;
    }
    default:
    {
        const auto target = positional();
        if (!target)
            return Fail("missing target: a proto name or all");
        options.target = std::string(*target);
        if (options.command == Command::Diff)
        {
            const auto left = positional();
            const auto right = positional();
            if (!left || !right)
                return Fail("diff needs two folders: diff <target> <dirA> <dirB>");
            options.in = PathFromUtf8(std::string(*left));
            options.other = PathFromUtf8(std::string(*right));
        }
        break;
    }
    }

    for (; index < args.size(); ++index)
    {
        const auto arg = args[index];
        const auto value = [&]() -> std::optional<std::string_view> {
            if (index + 1 >= args.size())
                return std::nullopt;
            return args[++index];
        };

        if (arg == "--lenient")
            options.lenient = true;
        else if (arg == "--allow-empty")
        {
            if (options.command != Command::Pack && options.command != Command::Unpack && options.command != Command::Convert)
                return Fail("--allow-empty only works with pack, unpack and convert");
            options.allowEmpty = true;
        }
        else if (arg == "--json")
        {
            if (options.command == Command::Sql || options.command == Command::Gen || options.command == Command::Import)
                return Fail("--json works with check, pack, unpack, convert, diff, update, migrate, lint, profiles and version");
            options.json = true;
        }
        else if (arg == "--apply")
            options.apply = true;
        else if (arg == "--dry-run" || arg == "--no-backup")
        {
            if (options.command != Command::Update && !(options.command == Command::Migrate && arg == "--dry-run"))
                return Fail(std::string(arg) + (arg == "--dry-run" ? " only works with update and migrate" : " only works with update"));
            (arg == "--dry-run" ? options.dryRun : options.noBackup) = true;
        }
        else if (arg == "--write-struct")
        {
            const auto text = value();
            const auto equals = text ? text->find('=') : std::string_view::npos;
            if (equals == std::string_view::npos || equals == 0 || equals + 1 == text->size())
                return Fail("--write-struct needs PROTO=STRUCT");
            options.writeStructs.emplace_back(std::string(text->substr(0, equals)), std::string(text->substr(equals + 1)));
        }
        else if (arg == "--to-profile")
        {
            const auto text = value();
            if (!text || options.command != Command::Migrate)
                return Fail("--to-profile NAME only works with migrate");
            options.toProfile = std::string(*text);
        }
        else if (arg == "--compress")
        {
            const auto text = value();
            if (!text || (*text != "lzo" && *text != "snappy"))
                return Fail("--compress needs lzo or snappy");
            options.compress = std::string(*text);
        }
        else if (arg == "--from" || arg == "--to" || arg == "--as")
        {
            const auto text = value();
            const auto format = text ? FormatOf(*text) : std::nullopt;
            if (!format)
                return Fail(std::string(arg) + " needs txt, sql or bin");
            (arg == "--to" ? options.to : options.from) = format;
        }
        else if (arg == "--in" || arg == "--out" || arg == "--config" || arg == "--schema")
        {
            const auto text = value();
            if (!text)
                return Fail(std::string(arg) + " needs a path");
            const auto path = PathFromUtf8(std::string(*text));
            if (arg == "--in")
                options.in = path;
            else if (arg == "--out")
            {
                options.out = path;
                options.outGiven = true;
            }
            else if (arg == "--config")
            {
                options.config = path;
                options.configGiven = true;
            }
            else
                options.schema = path;
        }
        else if (arg == "--countries")
        {
            // The list is optional: the next argument is it only when it is not another option.
            options.countries.emplace();
            if (index + 1 < args.size() && !args[index + 1].starts_with("--") && args[++index] != "all")
            {
                try
                {
                    options.countries = ParseCountryList(args[index]);
                }
                catch (const CountryError& error)
                {
                    return Fail(error.what());
                }
            }
        }
        else if (arg == "--no-countries")
            options.noCountries = true;
        else if (arg == "--country" || arg == "--base" || arg == "--names-base")
        {
            const auto text = value();
            if (!text)
                return Fail(std::string(arg) + " needs a country folder name");
            try
            {
                (arg == "--country" ? options.country : arg == "--base" ? options.base : options.namesBase) = NormalizeCountry(*text);
            }
            catch (const CountryError& error)
            {
                return Fail(error.what());
            }
        }
        else if (arg == "--struct" || arg == "--bind" || arg == "--namespace" || arg == "--include")
        {
            const auto text = value();
            if (!text)
                return Fail(std::string(arg) + " needs a value");
            auto& target = arg == "--struct" ? options.structName : arg == "--bind" ? options.bind : arg == "--namespace" ? options.ns : options.include;
            target = std::string(*text);
        }
        else
            return Fail("unknown option \"" + std::string(arg) + "\"");
    }

    switch (options.command)
    {
    case Command::Pack:
        if (options.to)
            return Fail("pack always writes the binary; use convert for other targets");
        options.from = options.from.value_or(Format::Text);
        options.to = Format::Bin;
        break;
    case Command::Unpack:
        if (options.from)
            return Fail("unpack always reads the binary; use convert for other sources");
        options.from = Format::Bin;
        options.to = options.to.value_or(Format::Text);
        break;
    case Command::Convert:
        if (!options.from || !options.to)
            return Fail("convert needs --from and --to");
        break;
    case Command::Check:
        options.from = options.from.value_or(Format::Text);
        break;
    case Command::Diff:
        options.from = options.from.value_or(Format::Bin);
        if (options.from == Format::Sql)
            return Fail("diff compares txt or bin folders");
        break;
    case Command::Gen:
        if (options.target == "all")
            return Fail("gen writes one header per proto; name the proto");
        if (options.structName.empty() || options.bind.empty() || !options.outGiven)
            return Fail("gen needs --struct, --bind and --out");
        break;
    default:
        break;
    }

    if (options.command == Command::Migrate && options.toProfile.empty())
        return Fail("migrate needs --to-profile NAME");
    const auto anyCountry = options.countries || !options.country.empty();
    if (options.noCountries && anyCountry)
        return Fail("--no-countries turns country mode off; drop the other country flags");
    if (options.countries && !options.country.empty())
        return Fail("--countries and --country don't go together");
    if ((!options.base.empty() || !options.namesBase.empty()) && !(options.command == Command::Unpack && options.countries))
        return Fail("--base and --names-base only work with unpack --countries");
    if (anyCountry && !CountryModeAllowed(options))
        return Fail("country mode works with txt and binaries only");
    if (options.countries && (options.command == Command::Convert || options.command == Command::Update))
        return Fail(std::string(options.command == Command::Convert ? "convert" : "update") + " works on one country: use --country CC");
    if ((!options.writeStructs.empty() || options.compress) && options.to != Format::Bin)
        return Fail("--write-struct and --compress only work when writing a binary (pack, convert --to bin)");
    if (options.apply && options.to != Format::Sql)
        return Fail("--apply only works with --to sql");
    return result;
}

}
