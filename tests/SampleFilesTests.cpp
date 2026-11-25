// Opt-in checks against real client protos. The folders are read-only references: files are copied to a temp folder
// first. An unset or missing folder skips the test.
// ETERPROTO_SAMPLES_V24: a v24 client's locale folder (per country an r156/r255 pair and an r199/r288 pair; br has only
// the second). Files are told apart by their record size, not their name.
// ETERPROTO_SAMPLES_V26: a V26 client's locale folder (item_proto r207, mob_proto r292, Snappy).
// ETERPROTO_SAMPLES_PACKPROTOS: an extracted PackProtos.py workspace.
#include <doctest/doctest.h>

#include "Commands.h"
#include "Profiles.h"
#include "Subprocess.h"

#include <eterproto/File.h>
#include <eterproto/ProtoFile.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <random>
#include <string_view>

using eterproto::app::Paths;
using eterproto::app::Report;

namespace {

std::filesystem::path SampleRoot(const char* variable)
{
    std::filesystem::path root;
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, variable) == 0 && value && *value)
        root = eterproto::app::PathFromUtf8(value);
    std::free(value);
    std::error_code ec;
    return !root.empty() && std::filesystem::is_directory(root, ec) ? root : std::filesystem::path{};
}

std::filesystem::path V24()
{
    return SampleRoot("ETERPROTO_SAMPLES_V24");
}

std::filesystem::path V26()
{
    return SampleRoot("ETERPROTO_SAMPLES_V26");
}

std::vector<std::filesystem::path> Countries(const std::filesystem::path& root)
{
    std::vector<std::filesystem::path> dirs;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(root, ec))
        if (entry.is_directory(ec))
            dirs.push_back(entry.path());
    std::sort(dirs.begin(), dirs.end());
    return dirs;
}

class TempDir
{
public:
    TempDir()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("eterproto_samples_" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() { std::filesystem::remove_all(path_); }
    const std::filesystem::path& Path() const { return path_; }

private:
    std::filesystem::path path_;
};

const eterproto::Schema& Profile(std::string_view name)
{
    static std::map<std::string, eterproto::Schema, std::less<>> cache;
    if (const auto it = cache.find(name); it != cache.end())
        return it->second;
    return cache.emplace(std::string(name), eterproto::app::LoadProfileSchema(std::string("builtin:") + std::string(name), {})).first->second;
}

std::vector<std::byte> Bytes(const std::filesystem::path& file)
{
    const auto text = eterproto::ReadFile(file);
    REQUIRE_MESSAGE(text, eterproto::PathToUtf8(file));
    const auto bytes = std::as_bytes(std::span(*text));
    return { bytes.begin(), bytes.end() };
}

eterproto::ProtoPayload Payload(const eterproto::Proto& proto, const std::filesystem::path& file)
{
    const auto bytes = Bytes(file);
    return proto.binary->container == eterproto::Container::Item ? eterproto::ReadItemProto(bytes, proto.binary->key)
                                                                  : eterproto::ReadMobProto(bytes, proto.binary->key);
}

// The binary in a country folder whose records have this size, found by content (file names don't say the struct).
std::optional<std::filesystem::path> SampleWithStride(const std::filesystem::path& country, std::string_view protoName, std::uint32_t stride)
{
    const auto& proto = Profile("r156").GetProto(protoName); // every sample uses the standard keys
    const auto prefix = std::string(protoName) + "_proto";
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(country, ec))
        if (entry.is_regular_file(ec) && !entry.path().has_extension() && eterproto::PathToUtf8(entry.path().filename()).starts_with(prefix))
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    for (const auto& file : files)
    {
        try
        {
            if (Payload(proto, file).stride == stride)
                return file;
        }
        catch (const std::exception&)
        {
        }
    }
    return std::nullopt;
}

std::filesystem::path RequireSample(const std::filesystem::path& country, std::string_view protoName, std::uint32_t stride)
{
    const auto file = SampleWithStride(country, protoName, stride);
    REQUIRE_MESSAGE(file, eterproto::PathToUtf8(country) << ": no " << protoName << " r" << stride);
    return *file;
}

struct Read
{
    std::vector<eterproto::Row> rows;
    std::string layout;
    std::size_t issues = 0;
};

// Copies <source> into a temp folder under the proto's binary name and reads it with the profile.
Read ReadSample(const char* profile, const char* protoName, const std::filesystem::path& source, const TempDir& dir)
{
    const auto& proto = Profile(profile).GetProto(protoName);
    std::filesystem::copy_file(source, dir.Path() / proto.binary->file, std::filesystem::copy_options::overwrite_existing);
    eterproto::Context ctx(true);
    Report report;
    Read read;
    read.rows = eterproto::app::LoadBin(proto, Paths{ dir.Path(), &proto }, ctx, &report);
    read.layout = report.layout;
    read.issues = ctx.Issues().size();
    return read;
}

}

TEST_CASE("v24 sample files read with the expected layout")
{
    const auto root = V24();
    if (root.empty())
    {
        MESSAGE("skipped: no v24 sample folder");
        return;
    }
    const TempDir dir;
    for (const auto& country : Countries(root))
    {
        const auto br = country.filename() == "br";
        CAPTURE(eterproto::PathToUtf8(country.filename()));
        if (const auto standard = SampleWithStride(country, "item", 156))
        {
            const auto item = ReadSample("r156", "item", *standard, dir);
            CHECK(item.layout == "r156");
            CHECK(item.rows.size() == 11002);
            const auto mob = ReadSample("r156", "mob", RequireSample(country, "mob", 255), dir);
            CHECK(mob.layout == "r255");
            CHECK(mob.rows.size() == 2864);
        }
        CHECK(br == !SampleWithStride(country, "item", 156));
        const auto item = ReadSample("r199", "item", RequireSample(country, "item", 199), dir);
        CHECK(item.layout == "r199");
        CHECK(item.rows.size() == (br ? 10935u : 11382u));
        CHECK(item.issues == 0);
        const auto mob = ReadSample("r199", "mob", RequireSample(country, "mob", 288), dir);
        CHECK(mob.layout == "r288");
        CHECK(mob.rows.size() == (br ? 2752u : 2884u));
        CHECK(mob.issues == 0);
    }
}

TEST_CASE("V26 sample files read as 207/292 and decode to the .raw payloads")
{
    const auto root = V26();
    if (root.empty())
    {
        MESSAGE("skipped: no V26 sample folder");
        return;
    }
    const TempDir dir;
    for (const auto& country : Countries(root))
    {
        CAPTURE(eterproto::PathToUtf8(country.filename()));
        const auto itemFile = RequireSample(country, "item", 207);
        const auto mobFile = RequireSample(country, "mob", 292);
        const auto item = ReadSample("r207", "item", itemFile, dir);
        CHECK(item.layout == "r207");
        CHECK(item.rows.size() == 12185);
        CHECK(item.issues == 0);
        const auto mob = ReadSample("r207", "mob", mobFile, dir);
        CHECK(mob.layout == "r292");
        CHECK(mob.rows.size() == 3164);
        CHECK(mob.issues == 0);

        std::error_code ec;
        if (std::filesystem::exists(country / "item_proto.raw", ec))
        {
            CHECK(Payload(Profile("r207").GetProto("item"), itemFile).data == Bytes(country / "item_proto.raw"));
            CHECK(Payload(Profile("r207").GetProto("mob"), mobFile).data == Bytes(country / "mob_proto.raw"));
        }
    }
}

namespace {

// bin -> txt -> bin with one profile; the decoded records must come back byte for byte (spacesTrimmed: except trailing
// spaces of names, which the txt format drops).
void CheckRoundTrip(const char* profile, const char* protoName, const std::filesystem::path& source, bool spacesTrimmed = false)
{
    const std::string label = std::string(profile) + " " + protoName + " " + eterproto::PathToUtf8(source);
    CAPTURE(label);
    const TempDir dir;
    const auto& proto = Profile(profile).GetProto(protoName);
    const auto original = Payload(proto, source);
    std::filesystem::copy_file(source, dir.Path() / proto.binary->file);
    eterproto::Context ctx(true);
    Report report;
    const Paths paths{ dir.Path(), &proto };
    auto rows = eterproto::app::LoadBin(proto, paths, ctx, &report);
    eterproto::app::SaveText(proto, rows, paths, report);
    eterproto::app::WriteOptions write;
    write.layout = proto.binary->FindReadable(report.layout);
    write.compress = original.compression;
    auto back = eterproto::app::LoadText(proto, paths, ctx, report);
    eterproto::app::SaveBin(proto, back, paths, ctx, report, write);
    for (const auto& issue : ctx.Issues())
        MESSAGE(eterproto::Describe(issue, proto.txtFile));
    const auto written = Payload(proto, dir.Path() / proto.binary->file);
    CHECK(written.count == original.count);
    CHECK(written.stride == original.stride);
    REQUIRE(written.data.size() == original.data.size());
    if (written.data != original.data && original.stride)
    {
        std::size_t differences = 0;
        for (std::size_t i = 0; i < original.data.size(); ++i)
        {
            if (written.data[i] == original.data[i])
                continue;
            // The txt format trims a name's trailing spaces, as DumpProto does (r156 files only; see the caller).
            if (spacesTrimmed && original.data[i] == std::byte{ ' ' } && written.data[i] == std::byte{ 0 })
                continue;
            if (differences++ < 5)
                MESSAGE("record " << i / original.stride << " offset " << i % original.stride << ": " << std::to_integer<int>(original.data[i])
                                  << " -> " << std::to_integer<int>(written.data[i]));
        }
        CHECK(differences == 0);
    }
}

}

TEST_CASE("Sample bin -> txt -> bin keeps every record byte")
{
    if (const auto root = V24(); !root.empty())
    {
        const auto de = root / "de";
        CheckRoundTrip("r156", "mob", RequireSample(de, "mob", 255), true); // one German mob name ends in a space
        CheckRoundTrip("r199", "item", RequireSample(de, "item", 199));
        CheckRoundTrip("r199", "mob", RequireSample(de, "mob", 288));
    }
    if (const auto root = V26(); !root.empty())
    {
        const auto de = root / "de";
        CheckRoundTrip("r207", "item", RequireSample(de, "item", 207));
        CheckRoundTrip("r207", "mob", RequireSample(de, "mob", 292));
    }
}

TEST_CASE("V26 mobs keep their AI flag bits above 31")
{
    const auto root = V26();
    if (root.empty())
        return;
    const TempDir dir;
    const auto read = ReadSample("r207", "mob", RequireSample(root / "de", "mob", 292), dir);
    const auto& mob = Profile("r207").GetProto("mob");
    std::map<std::int64_t, std::uint64_t> flags;
    for (const auto& row : read.rows)
        flags[row[mob.Find("vnum")].number] = static_cast<std::uint64_t>(row[mob.Find("ai_flags")].number);
    for (const auto vnum : { 6897, 20494, 20874 })
    {
        CAPTURE(vnum);
        CHECK((flags.at(vnum) >> 32) != 0);
    }
}

TEST_CASE("r156 still reports the 23 SUB_TYPE values it has no token for in v24 item_proto")
{
    const auto root = V24();
    if (root.empty())
        return;
    const TempDir dir;
    const auto& item = Profile("r156").GetProto("item");
    std::filesystem::copy_file(RequireSample(root / "de", "item", 156), dir.Path() / item.binary->file);
    eterproto::Context ctx(true);
    const auto rows = eterproto::app::LoadBin(item, Paths{ dir.Path(), &item }, ctx);
    eterproto::app::CheckRows(item, rows, ctx);
    const auto subtypes = std::count_if(ctx.Issues().begin(), ctx.Issues().end(), [](const eterproto::Issue& issue) { return issue.column == "SUB_TYPE"; });
    CHECK(subtypes == 23);
}

namespace {

// The PackProtos.py workspace (shared txt + <country>/*_names.txt); only through ETERPROTO_SAMPLES_PACKPROTOS.
std::filesystem::path PackProtos()
{
    return SampleRoot("ETERPROTO_SAMPLES_PACKPROTOS");
}

eterproto::app::ProcessResult Cli(const std::filesystem::path& dir, std::vector<std::string> args)
{
    std::filesystem::create_directories(dir / "home");
    args.insert(args.begin(), ETERPROTO_EXE);
    return eterproto::app::RunProcess(args, {}, { { "USERPROFILE", eterproto::PathToUtf8(dir / "home") } });
}

}

TEST_CASE("PackProtos sample: mobs pack for every country and the hydra doors stay nameless")
{
    const auto root = PackProtos();
    if (root.empty())
    {
        MESSAGE("skipped: ETERPROTO_SAMPLES_PACKPROTOS is not set");
        return;
    }
    const TempDir dir;
    std::filesystem::copy_file(root / "mob_proto.txt", dir.Path() / "mob_proto.txt");
    std::size_t countries = 0;
    for (const auto& country : Countries(root))
    {
        const auto names = country / "mob_names.txt";
        if (!std::filesystem::exists(names))
            continue;
        std::filesystem::create_directories(dir.Path() / country.filename());
        std::filesystem::copy_file(names, dir.Path() / country.filename() / "mob_names.txt");
        ++countries;
    }
    REQUIRE(countries == 16);
    const auto result = Cli(dir.Path(), { "pack", "mob", "--countries", "--schema", "r156", "--in", eterproto::PathToUtf8(dir.Path()), "--out",
        eterproto::PathToUtf8(dir.Path() / "_out") });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);

    const auto& mob = Profile("r156").GetProto("mob");
    for (const auto& country : Countries(dir.Path() / "_out"))
    {
        CAPTURE(eterproto::PathToUtf8(country.filename()));
        eterproto::Context ctx;
        std::map<std::int64_t, std::string> names;
        for (const auto& row : eterproto::app::LoadBin(mob, Paths{ country, &mob }, ctx))
            names[row[mob.key].number] = row[mob.locale].text;
        CHECK(names.at(3970).empty());
        CHECK(names.at(3974).empty()); // its Korean name is "Unknow02"
    }
}

TEST_CASE("v24 sample: the client locales unpack into one shared txt, br reported")
{
    const auto root = V24();
    if (root.empty())
    {
        MESSAGE("skipped: no v24 samples");
        return;
    }
    const TempDir dir;
    for (const auto& country : Countries(root))
    {
        const auto item = SampleWithStride(country, "item", 199);
        const auto mob = SampleWithStride(country, "mob", 288);
        if (!item || !mob)
            continue;
        const auto to = dir.Path() / "client" / country.filename();
        std::filesystem::create_directories(to);
        std::filesystem::copy_file(*item, to / "item_proto");
        std::filesystem::copy_file(*mob, to / "mob_proto");
    }
    const auto work = dir.Path() / "work";
    const auto result = Cli(dir.Path(), { "unpack", "all", "--countries", "--schema", "r199", "--in", eterproto::PathToUtf8(dir.Path() / "client"),
        "--out", eterproto::PathToUtf8(work) });
    INFO(result.err);
    REQUIRE(result.exitCode == 0);
    CHECK(result.out.find("item: base en (11382 rows)") != std::string::npos);
    CHECK(result.out.find("mob: base en (2884 rows)") != std::string::npos);
    CHECK(result.out.find("warning: br: lacks") != std::string::npos);
    const auto& item = Profile("r199").GetProto("item");
    eterproto::Context ctx(true);
    Report report;
    CHECK(eterproto::app::LoadText(item, Paths{ work, &item }, ctx, report).size() >= 11382);
    CHECK(std::filesystem::exists(work / "br" / "item_names.txt"));
    CHECK(std::filesystem::exists(work / "item_names.txt"));
}
