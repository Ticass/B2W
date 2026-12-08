#pragma once
// The launcher's updater: which build each release channel offers (the
// <channel>.json files CI writes on the update-channels release, see
// tools/publish_channel.ps1), downloading and staging it beside the portable
// folder, and the folder swap B2WUpdate.exe performs once B2W has exited.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace w2b::launcher::update
{
    namespace fs = std::filesystem;

    struct Package
    {
        std::string name, url, sha256;
        uint64_t size = 0;
    };

    // one channel's current build (<channel>.json, schema 1)
    struct Build
    {
        std::string channel, label, version, commit, branch, tag, published, notesUrl;
        Package windows; // the Linux package is the same programs: Wine installs update from this one too
    };

    // the running build and the folder it was started from
    struct Installed
    {
        fs::path folder;
        std::string channel, label, commit;
        bool updatable = false;
        std::string reason; // why not, when not updatable
    };

    enum class Offer
    {
        None,   // this build is already what the channel offers
        Update, // a newer build on the same channel
        Switch  // the selected channel offers another build
    };

    // what the user chose, in %LOCALAPPDATA%\WawConverter\update.json (apart from the build
    // settings, which go to the converter)
    struct Preferences
    {
        std::string channel; // stable, nightly or test; empty = the installed build's channel
        bool checkOnStart = true;
        std::string skipped; // a commit the user chose to skip: no banner until another build
        static Preferences Load();
        void Save() const;
    };

    // the channels, in menu order, and their display names
    const std::vector<std::string>& Channels();
    std::string ChannelName(const std::string& channel);
    // where a channel's file is published; W2B_UPDATE_BASE replaces the base (local tests)
    std::string ChannelUrl(const std::string& channel);

    Build ParseBuild(const std::string& json); // throws std::runtime_error when the file is not a channel file
    Offer Compare(const Installed& installed, const Build& build);
    Installed CurrentInstall();
    // the channel to check: the user's choice, else the installed build's (stable for a local build)
    std::string SelectedChannel(const Preferences& preferences, const Installed& installed);

    // HTTPS through WinHTTP (Wine has it too); redirects are followed. Throws on failure.
    std::string HttpGet(const std::string& url);
    // progress(done, total) returns false to cancel (throws "cancelled")
    using Progress = std::function<bool(uint64_t done, uint64_t total)>;
    void Download(const Package& package, const fs::path& target, const Progress& progress);

    // the folders beside the portable folder: the next build, and the one before
    fs::path StagingFolder(const fs::path& install);
    fs::path PreviousFolder(const fs::path& install);
    fs::path UpdatesDirectory(); // downloads, the updater copy and its log
    // extract the package zip into folder (its single top folder stripped) and check it is the expected build
    void Stage(const fs::path& zip, const fs::path& folder, const std::string& commit);
    // a build folder's label (build-info.json), for the rollback button
    std::optional<std::string> FolderLabel(const fs::path& folder);
    // false with the reason when the folder beside install cannot be written (Program Files, read-only media)
    bool CanWriteBeside(const fs::path& install, std::string& reason);

    // The swap B2WUpdate.exe performs: install moves aside, incoming takes its place, then the
    // aside folder becomes the previous build (keep = rollback target). Top-level entries of the old
    // folder its package-files.txt does not list (the user's files, Linux launchers) move into the new
    // one. On failure everything is moved back and the error is thrown.
    void Swap(const fs::path& install, const fs::path& incoming, const std::function<void(const std::string&)>& log);
    // the file one swap writes for the launcher to report on its next start
    fs::path ResultFile();

    // copy the updater out of the folder it will replace and start it; B2W must exit next
    void LaunchUpdater(const fs::path& updater, const fs::path& install, const fs::path& incoming);
} // namespace w2b::launcher::update
