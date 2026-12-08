// Launcher services: process streaming, cancellation, naming rules.
#include "launcher/build.h"
#include "launcher/diagnostics.h"
#include "launcher/update.h"
#include "core/zipwrite.h"
#include "core/zip.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

using namespace w2b::launcher;

namespace
{
    std::filesystem::path Temp(const char* name)
    {
        return std::filesystem::temp_directory_path() / "w2b_launcher_tests" / name;
    }
} // namespace

TEST_CASE("runner streams lines, keeps the exit code and writes a CRLF log")
{
    std::vector<std::string> lines;
    ProcessRunner runner([&](const std::string& line) { lines.push_back(line); });
    const auto log = Temp("echo.log");
    const int code = runner.Run({"cmd.exe", "/c", "echo first&& echo second  && exit 3"}, log);
    CHECK(code == 3);
    REQUIRE(lines.size() == 2);
    CHECK(lines[0] == "first");
    CHECK(lines[1] == "second");
    std::ifstream stream(log, std::ios::binary);
    std::stringstream text;
    text << stream.rdbuf();
    CHECK(text.str() == "first\r\nsecond\r\n");
}

TEST_CASE("cancel ends the whole process tree")
{
    ProcessRunner runner([](const std::string&) {});
    std::thread stopper([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        runner.Cancel();
    });
    const auto start = std::chrono::steady_clock::now();
    // a child of the child: ping keeps running unless the job ends it
    runner.Run({"cmd.exe", "/c", "ping -n 30 127.0.0.1 >nul"}, Temp("cancel.log"));
    stopper.join();
    CHECK(runner.Cancelled());
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(10));
    CHECK(runner.Run({"cmd.exe", "/c", "echo late"}, Temp("late.log")) == -1);
}

TEST_CASE("map names follow launcher.project_name")
{
    CHECK(ProjectName("C:/mods/x/nazi_zombie_ccube_u.ff") == "zm_ccube_u_waw");
    CHECK(ProjectName("C:/mods/Clinic Of Evil/mod.ff") == "zm_clinic_of_evil_waw");
    CHECK(ProjectName("C:/mods/x/ZM_Fancy-Map!!.ff") == "zm_fancy_map_waw");
    CHECK(ProjectName("C:/mods/x/___.ff") == "zm_map_waw");
    CHECK(ValidateProject("zm_ok_1").empty());
    CHECK_FALSE(ValidateProject("Bad Name").empty());
}

TEST_CASE("diagnostics carry a built map's warnings, menus and the WaW files it read")
{
    namespace fs = std::filesystem;
    const auto root = Temp("diagnostics");
    fs::remove_all(root);
    Settings settings;
    settings.work = (root / "work").string();
    settings.project = "zm_diag_test";
    settings.waw = (root / "waw").string();
    settings.waw_tools = settings.waw;
    settings.fastfile = (root / "map/nazi_zombie_diag.ff").string();
    auto write = [](const fs::path& path, const std::string& text) {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    };
    write(root / "waw/zone/english/common.ff", std::string(3 << 20, 'z')); // sampled: first and last MiB
    write(root / "waw/raw/ui/ingame.txt", "{\n    loadMenu { \"ui/broken.menu\" }\n}\n");
    write(root / "waw/raw/ui/broken.menu", "#define F(a) a\nF(1\n");
    write(root / "map/nazi_zombie_diag.ff", "ff");
    const auto build = BuildPaths::ForSettings(settings).root;
    const auto zoneRaw = build / "stage/zone_raw/zm_diag_test";
    write(zoneRaw / "bridge_stage.report.json", R"({"errors": [], "warnings": ["FRAMEWORK_BO2 pause menu: Unterminated macro call; BO2 pause menu kept"]})");
    write(zoneRaw / "content_source/waw_menu.json", R"({"script_menus": ["tom"]})");
    write(zoneRaw / "zm/waw_menus.csv", "menu:tom,0 0 150 300 0 0\n");
    write(zoneRaw / "content_source/geometry.json", "{}"); // not about menus, HUD or fonts: left out

    const auto bundle = CreateBundle(settings, "console line\n");
    CHECK(bundle.filename().string().find("-diagnostics-") != std::string::npos);
    std::map<std::string, std::string> files;
    {
        w2b::zip::Archive archive(bundle);
        for (const auto& entry : archive.Entries())
            files[entry.name] = archive.Read(entry);
    }
    CHECK(files["warnings.txt"].find("FRAMEWORK_BO2 pause menu: Unterminated macro call") != std::string::npos);
    CHECK(files.contains("build/stage/zone_raw/zm_diag_test/content_source/waw_menu.json"));
    CHECK(files.contains("build/stage/zone_raw/zm_diag_test/zm/waw_menus.csv"));
    CHECK(!files.contains("build/stage/zone_raw/zm_diag_test/content_source/geometry.json"));
    CHECK(files["raw_ui/broken.menu"] == "#define F(a) a\nF(1\n");
    const auto environment = files["environment.json"];
    CHECK(environment.find("\"english/common.ff\"") != std::string::npos);
    CHECK(environment.find("\"sampled\": true") != std::string::npos);
    CHECK(environment.find("\"nazi_zombie_diag.ff\"") != std::string::npos);
    CHECK(files["console.log"] == "console line\n");
    fs::remove_all(root);
}

TEST_CASE("a warm rebuild knows when an older converter build extracted the map's files")
{
    namespace fs = std::filesystem;
    const auto root = Temp("map_cache");
    fs::remove_all(root);
    Settings settings;
    settings.work = (root / "work").string();
    settings.project = "zm_cache_test";
    settings.fastfile = (root / "map/nazi_zombie_cache.ff").string();
    const auto build = BuildPaths::ForSettings(settings).root;
    CHECK(OlderMapCache(settings).empty()); // never built
    fs::create_directories(build);
    std::ofstream(build / "build.log") << "built";
    CHECK(OlderMapCache(settings) == std::vector<std::string>{"a converter older than build stamps"});
    auto stamp = [&](const std::string& json) { std::ofstream(build / "map_cache.json", std::ios::trunc) << json; };
    stamp(R"({"extracted_by": {"nazi_zombie_cache.ff": ")" + BuildLabel() + R"(", "mod.ff": ")" + BuildLabel() + R"("}})");
    CHECK(OlderMapCache(settings).empty());
    stamp(R"({"extracted_by": {"nazi_zombie_cache.ff": ")" + BuildLabel() + R"(", "mod.ff": "Test build #200"}})");
    CHECK(OlderMapCache(settings) == std::vector<std::string>{"Test build #200"});
    fs::remove_all(root);
}

namespace
{
    namespace u = w2b::launcher::update;

    std::string Slurp(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        std::stringstream text;
        text << stream.rdbuf();
        return text.str();
    }

    void Put(const std::filesystem::path& path, const std::string& text)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }

    const char* CHANNEL_FILE = R"({"schema": 1, "channel": "nightly", "label": "Nightly 2026-12-08", "version": "0.2.16",
        "commit": "0123456789abcdef0123456789abcdef01234567", "branch": "main", "tag": "nightly-2026-12-08-9",
        "published": "2026-12-08T05:10:00Z", "run": 9, "notes_url": "https://example.test/notes",
        "packages": {"windows": {"name": "WawConverter-Windows.zip", "url": "https://example.test/w.zip",
            "sha256": "ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef0123456789", "size": 1234},
            "linux": {"name": "WawConverter-Linux-x86_64.tar.gz", "url": "https://example.test/l.tgz",
            "sha256": "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789", "size": 99}}})";
} // namespace

TEST_CASE("an update channel file names the build and its Windows package")
{
    const auto build = u::ParseBuild(CHANNEL_FILE);
    CHECK(build.channel == "nightly");
    CHECK(build.label == "Nightly 2026-12-08");
    CHECK(build.commit == "0123456789abcdef0123456789abcdef01234567");
    CHECK(build.notesUrl == "https://example.test/notes");
    CHECK(build.windows.url == "https://example.test/w.zip");
    CHECK(build.windows.size == 1234);
    CHECK(build.windows.sha256 == "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789");

    std::string newer = CHANNEL_FILE;
    newer.replace(newer.find("\"schema\": 1"), 11, "\"schema\": 2");
    CHECK_THROWS_WITH(u::ParseBuild(newer), "the channel file needs a newer launcher (schema 2)");
    CHECK_THROWS(u::ParseBuild("<html>rate limited</html>"));
    CHECK_THROWS(u::ParseBuild(R"({"schema": 1, "channel": "test", "commit": "abc", "packages": {}})"));
}

TEST_CASE("a channel build is offered when its commit differs")
{
    const auto build = u::ParseBuild(CHANNEL_FILE);
    u::Installed installed;
    installed.channel = "nightly";
    installed.commit = build.commit;
    CHECK(u::Compare(installed, build) == u::Offer::None);
    installed.commit = "1111111111111111111111111111111111111111";
    CHECK(u::Compare(installed, build) == u::Offer::Update);
    installed.channel = "stable";
    CHECK(u::Compare(installed, build) == u::Offer::Switch);

    u::Preferences preferences;
    CHECK(u::SelectedChannel(preferences, installed) == "stable");
    preferences.channel = "test";
    CHECK(u::SelectedChannel(preferences, installed) == "test");
    preferences.channel = "bogus";
    installed.channel = "local";
    CHECK(u::SelectedChannel(preferences, installed) == "stable");
}

TEST_CASE("a downloaded package is unpacked without its top folder and checked")
{
    namespace fs = std::filesystem;
    const auto root = Temp("stage");
    fs::remove_all(root);
    const auto zipPath = root / "package.zip";
    fs::create_directories(root);
    {
        w2b::zip::Writer writer(zipPath);
        writer.Add("WawConverter/B2W.exe", "launcher");
        writer.Add("WawConverter/B2WUpdate.exe", "updater");
        writer.Add("WawConverter/build-info.json", R"({"channel": "test", "label": "Test build #9", "commit": "abc123"})");
        writer.Add("WawConverter/tools/bin/decoder.exe", "decoder");
        writer.Close();
    }
    const auto staged = root / "WawConverter.new";
    u::Stage(zipPath, staged, "abc123");
    CHECK(Slurp(staged / "B2W.exe") == "launcher");
    CHECK(Slurp(staged / "tools" / "bin" / "decoder.exe") == "decoder");
    CHECK(u::FolderLabel(staged) == "Test build #9");
    CHECK_THROWS_WITH(u::Stage(zipPath, staged, "fff999"), "the package is build abc123, not the channel's fff999");

    const auto evil = root / "evil.zip";
    {
        w2b::zip::Writer writer(evil);
        writer.Add("WawConverter/B2W.exe", "launcher");
        writer.Add("WawConverter/../outside.txt", "no");
        writer.Close();
    }
    CHECK_THROWS(u::Stage(evil, root / "evil", ""));
    CHECK_FALSE(fs::exists(root / "outside.txt"));
    fs::remove_all(root);
}

TEST_CASE("an update swaps the folder, keeps the user's files and the build before")
{
    namespace fs = std::filesystem;
    const auto root = Temp("swap");
    fs::remove_all(root);
    const auto install = root / "WawConverter";
    Put(install / "B2W.exe", "old");
    Put(install / "retired.dll", "old only");
    Put(install / "package-files.txt", "B2W.exe\nretired.dll\npackage-files.txt\n");
    Put(install / "build-info.json", R"({"label": "Nightly 1"})");
    Put(install / "WawConverter", "#!/bin/sh linux launcher");
    Put(install / "builds" / "map" / "mod.ff", "user build");
    Put(u::PreviousFolder(install) / "B2W.exe", "older");

    const auto incoming = u::StagingFolder(install);
    Put(incoming / "B2W.exe", "new");
    Put(incoming / "package-files.txt", "B2W.exe\nbuild-info.json\npackage-files.txt\n");
    Put(incoming / "build-info.json", R"({"label": "Nightly 2"})");

    std::vector<std::string> log;
    u::Swap(install, incoming, [&](const std::string& line) { log.push_back(line); });
    CHECK(Slurp(install / "B2W.exe") == "new");
    CHECK_FALSE(fs::exists(install / "retired.dll"));
    CHECK(Slurp(install / "WawConverter") == "#!/bin/sh linux launcher");
    CHECK(Slurp(install / "builds" / "map" / "mod.ff") == "user build");
    CHECK_FALSE(fs::exists(incoming));
    CHECK(Slurp(u::PreviousFolder(install) / "B2W.exe") == "old");
    CHECK(Slurp(u::PreviousFolder(install) / "retired.dll") == "old only");
    CHECK(u::FolderLabel(u::PreviousFolder(install)) == "Nightly 1");
    CHECK_FALSE(log.empty());

    // a rollback is the same swap the other way: the newer build becomes the previous one
    u::Swap(install, u::PreviousFolder(install), [](const std::string&) {});
    CHECK(Slurp(install / "B2W.exe") == "old");
    CHECK(Slurp(install / "builds" / "map" / "mod.ff") == "user build");
    CHECK(Slurp(install / "WawConverter") == "#!/bin/sh linux launcher");
    CHECK(Slurp(u::PreviousFolder(install) / "B2W.exe") == "new");
    CHECK(u::FolderLabel(install) == "Nightly 1");

    // a missing incoming folder changes nothing
    CHECK_THROWS(u::Swap(install, root / "nothing", [](const std::string&) {}));
    CHECK(Slurp(install / "B2W.exe") == "old");
    fs::remove_all(root);
}
