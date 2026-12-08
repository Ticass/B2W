// The launcher's updater (see update.h).
#include "update.h"

#include "diagnostics.h"
#include "settings.h"

#include "core/files.h"
#include "core/text.h"
#include "core/zip.h"

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <chrono>
#include <fstream>
#include <set>
#include <stdexcept>
#include <thread>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")

namespace w2b::launcher::update
{
    namespace
    {
        constexpr const char* DEFAULT_BASE = "https://github.com/Ticass/B2W/releases/download/update-channels/";

        std::wstring Wide(const std::string& utf8)
        {
            if (utf8.empty())
                return {};
            const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
            std::wstring out(static_cast<size_t>(size), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), size);
            return out;
        }

        std::string Text(const util::Json& data, const char* key)
        {
            const auto it = data.find(key);
            return it != data.end() && it->is_string() ? it->get<std::string>() : std::string();
        }

        bool Exists(const fs::path& path)
        {
            std::error_code error;
            return fs::exists(path, error);
        }

        fs::path Sibling(const fs::path& install, const wchar_t* suffix)
        {
            auto folder = install;
            if (!folder.has_filename())
                folder = folder.parent_path();
            return folder.parent_path() / (folder.filename().wstring() + suffix);
        }

        std::string LastError(const std::string& what)
        {
            return what + " (Windows error " + std::to_string(GetLastError()) + ")";
        }

        struct Handle
        {
            HINTERNET h = nullptr;
            explicit Handle(HINTERNET value) : h(value) {}
            ~Handle()
            {
                if (h)
                    WinHttpCloseHandle(h);
            }
            Handle(const Handle&) = delete;
            Handle& operator=(const Handle&) = delete;
        };

        // GET url, handing each chunk to sink (false stops: "cancelled"); total is the Content-Length or 0
        void Request(const std::string& url, const std::function<bool(const char*, size_t, uint64_t total)>& sink)
        {
            const auto wide = Wide(url);
            URL_COMPONENTS parts{sizeof parts};
            wchar_t host[256]{}, path[4096]{};
            parts.lpszHostName = host;
            parts.dwHostNameLength = static_cast<DWORD>(std::size(host));
            parts.lpszUrlPath = path;
            parts.dwUrlPathLength = static_cast<DWORD>(std::size(path));
            parts.dwSchemeLength = 1;
            parts.dwExtraInfoLength = 1;
            if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts))
                throw std::runtime_error("not a URL: " + url);
            std::wstring target = path;
            if (parts.lpszExtraInfo && parts.dwExtraInfoLength)
                target.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);

            const auto agent = Wide(std::string("B2W-Updater/") + Version());
            HINTERNET session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
            if (!session) // before Windows 8.1, and older Wine
                session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
            Handle s(session);
            if (!s.h)
                throw std::runtime_error(LastError("cannot start WinHTTP"));
            WinHttpSetTimeouts(s.h, 15000, 15000, 30000, 30000);
            Handle c(WinHttpConnect(s.h, host, parts.nPort, 0));
            if (!c.h)
                throw std::runtime_error(LastError("cannot reach " + url));
            const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
            Handle r(WinHttpOpenRequest(c.h, L"GET", target.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
            if (!r.h)
                throw std::runtime_error(LastError("cannot request " + url));
            if (!WinHttpSendRequest(r.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(r.h, nullptr))
                throw std::runtime_error(LastError("no answer from " + url));
            DWORD status = 0, size = sizeof status;
            WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
            if (status != 200)
                throw std::runtime_error("HTTP " + std::to_string(status) + " from " + url);
            wchar_t length[32]{};
            DWORD lengthSize = sizeof length;
            uint64_t total = 0;
            if (WinHttpQueryHeaders(r.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, length, &lengthSize, WINHTTP_NO_HEADER_INDEX))
                total = _wcstoui64(length, nullptr, 10);
            std::string buffer(1 << 16, '\0');
            for (;;)
            {
                DWORD read = 0;
                if (!WinHttpReadData(r.h, buffer.data(), static_cast<DWORD>(buffer.size()), &read))
                    throw std::runtime_error(LastError("download interrupted: " + url));
                if (read == 0)
                    break;
                if (!sink(buffer.data(), read, total))
                    throw std::runtime_error("cancelled");
            }
        }

        class Sha256
        {
        public:
            Sha256()
            {
                if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr, 0, 0) != 0)
                    throw std::runtime_error("SHA-256 unavailable");
            }
            ~Sha256()
            {
                BCryptDestroyHash(hash);
            }
            Sha256(const Sha256&) = delete;
            Sha256& operator=(const Sha256&) = delete;
            void Add(const char* data, size_t size)
            {
                BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(data)), static_cast<ULONG>(size), 0);
            }
            std::string Hex()
            {
                unsigned char digest[32];
                BCryptFinishHash(hash, digest, sizeof digest, 0);
                static constexpr char hex[] = "0123456789abcdef";
                std::string out;
                for (const unsigned char b : digest)
                    out += hex[b >> 4], out += hex[b & 15];
                return out;
            }

        private:
            BCRYPT_HASH_HANDLE hash = nullptr;
        };

        // MoveFileEx with retries: Explorer, an antivirus scan or a closing B2W can hold the folder for a moment
        void Move(const fs::path& from, const fs::path& to, const std::function<void(const std::string&)>& log, int seconds = 60)
        {
            for (int attempt = 0;; attempt++)
            {
                if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH))
                    return;
                const DWORD error = GetLastError();
                if (attempt >= seconds * 2 || (error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION))
                    throw std::runtime_error("cannot move " + files::Utf8(from) + " to " + files::Utf8(to) + " (Windows error " + std::to_string(error) +
                                             (error == ERROR_ACCESS_DENIED || error == ERROR_SHARING_VIOLATION
                                                  ? "; close other B2W windows and any Explorer window or program using that folder)"
                                                  : ")"));
                if (attempt == 0)
                    log("Waiting for " + files::Utf8(from) + " to be released...");
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
            }
        }

        std::set<std::string> PackageFiles(const fs::path& folder)
        {
            std::set<std::string> names;
            std::ifstream stream(folder / "package-files.txt");
            for (std::string line; std::getline(stream, line);)
            {
                while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
                    line.pop_back();
                if (!line.empty())
                    names.insert(Lower(line));
            }
            return names;
        }
    } // namespace

    const std::vector<std::string>& Channels()
    {
        static const std::vector<std::string> channels{"stable", "nightly", "test"};
        return channels;
    }

    std::string ChannelName(const std::string& channel)
    {
        return channel == "stable" ? "Stable" : channel == "nightly" ? "Nightly" : channel == "test" ? "Test build" : "Local build";
    }

    std::string ChannelUrl(const std::string& channel)
    {
        const wchar_t* base = _wgetenv(L"W2B_UPDATE_BASE");
        std::string root = base && *base ? files::Utf8(fs::path(base)) : std::string(DEFAULT_BASE);
        if (!root.empty() && root.back() != '/')
            root += '/';
        return root + channel + ".json";
    }

    Build ParseBuild(const std::string& json)
    {
        util::Json data;
        try
        {
            data = util::Json::parse(json);
        }
        catch (const std::exception&)
        {
            throw std::runtime_error("the channel file is not JSON");
        }
        if (!data.is_object() || !data.contains("schema") || !data["schema"].is_number_integer())
            throw std::runtime_error("the channel file has no schema");
        if (data["schema"].get<int>() != 1)
            throw std::runtime_error("the channel file needs a newer launcher (schema " + std::to_string(data["schema"].get<int>()) + ")");
        Build build;
        build.channel = Text(data, "channel");
        build.label = Text(data, "label");
        build.version = Text(data, "version");
        build.commit = Text(data, "commit");
        build.branch = Text(data, "branch");
        build.tag = Text(data, "tag");
        build.published = Text(data, "published");
        build.notesUrl = Text(data, "notes_url");
        const auto packages = data.find("packages");
        if (packages == data.end() || !packages->is_object() || !packages->contains("windows"))
            throw std::runtime_error("the channel file lists no Windows package");
        const auto& windows = (*packages)["windows"];
        build.windows.name = Text(windows, "name");
        build.windows.url = Text(windows, "url");
        build.windows.sha256 = Lower(Text(windows, "sha256"));
        if (windows.contains("size") && windows["size"].is_number_unsigned())
            build.windows.size = windows["size"].get<uint64_t>();
        if (build.commit.empty() || build.windows.url.empty() || build.windows.sha256.size() != 64 || !build.windows.size)
            throw std::runtime_error("the channel file is incomplete");
        if (build.label.empty())
            build.label = ChannelName(build.channel) + " " + build.commit.substr(0, 7);
        return build;
    }

    Offer Compare(const Installed& installed, const Build& build)
    {
        if (build.commit.empty() || build.commit == installed.commit)
            return Offer::None;
        return build.channel == installed.channel ? Offer::Update : Offer::Switch;
    }

    Installed CurrentInstall()
    {
        Installed installed;
        wchar_t buffer[MAX_PATH * 4];
        const auto length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
        installed.folder = fs::path(std::wstring(buffer, length)).parent_path();
        installed.channel = BuildChannel();
        installed.label = BuildLabel();
        installed.commit = BuildCommit();
        if (installed.channel == "local" || installed.commit.empty())
            installed.reason = "This is a local build: it is never replaced. Download a release to get updates.";
        else if (!Exists(installed.folder / "build-info.json") || !Exists(installed.folder / "B2WUpdate.exe"))
            installed.reason = "This folder is not a complete release package (build-info.json or B2WUpdate.exe is missing).";
        else
            installed.updatable = true;
        return installed;
    }

    std::string SelectedChannel(const Preferences& preferences, const Installed& installed)
    {
        for (const auto& channel : Channels())
            if (preferences.channel == channel)
                return channel;
        for (const auto& channel : Channels())
            if (installed.channel == channel)
                return channel;
        return "stable";
    }

    Preferences Preferences::Load()
    {
        Preferences preferences;
        try
        {
            const auto data = util::Json::parse(files::ReadText(UserDirectory() / "update.json"));
            preferences.channel = Text(data, "channel");
            preferences.skipped = Text(data, "skipped");
            if (data.contains("check_on_start") && data["check_on_start"].is_boolean())
                preferences.checkOnStart = data["check_on_start"].get<bool>();
        }
        catch (const std::exception&)
        {
        }
        return preferences;
    }

    void Preferences::Save() const
    {
        util::Json data = util::Json::object();
        data["channel"] = channel;
        data["check_on_start"] = checkOnStart;
        data["skipped"] = skipped;
        files::WriteText(UserDirectory() / "update.json", util::JsonDumps(data, 2));
    }

    std::string HttpGet(const std::string& url)
    {
        std::string body;
        Request(url, [&](const char* data, const size_t size, uint64_t)
                {
                    body.append(data, size);
                    return body.size() < (16u << 20);
                });
        return body;
    }

    void Download(const Package& package, const fs::path& target, const Progress& progress)
    {
        fs::create_directories(target.parent_path());
        auto part = target;
        part += L".part";
        uint64_t done = 0;
        Sha256 hash;
        {
            std::ofstream out(part, std::ios::binary | std::ios::trunc);
            if (!out)
                throw std::runtime_error("cannot write " + files::Utf8(part));
            Request(package.url, [&](const char* data, const size_t size, const uint64_t total)
                    {
                        out.write(data, static_cast<std::streamsize>(size));
                        hash.Add(data, size);
                        done += size;
                        return out.good() && (!progress || progress(done, total ? total : package.size));
                    });
            out.close();
            if (!out)
                throw std::runtime_error("cannot write " + files::Utf8(part) + " (disk full?)");
        }
        std::error_code error;
        if (done != package.size)
        {
            fs::remove(part, error);
            throw std::runtime_error("the download is " + std::to_string(done) + " bytes, not " + std::to_string(package.size));
        }
        if (hash.Hex() != package.sha256)
        {
            fs::remove(part, error);
            throw std::runtime_error("the download does not match its SHA-256 checksum");
        }
        fs::remove(target, error);
        fs::rename(part, target);
    }

    fs::path StagingFolder(const fs::path& install)
    {
        return Sibling(install, L".new");
    }

    fs::path PreviousFolder(const fs::path& install)
    {
        return Sibling(install, L".previous");
    }

    fs::path UpdatesDirectory()
    {
        return UserDirectory() / "updates";
    }

    fs::path ResultFile()
    {
        return UpdatesDirectory() / "last-update.json";
    }

    void Stage(const fs::path& zipPath, const fs::path& folder, const std::string& commit)
    {
        std::error_code error;
        fs::remove_all(folder, error);
        zip::Archive archive(zipPath);
        const auto& entries = archive.Entries();
        if (entries.empty())
            throw std::runtime_error("the package is empty");
        // CreateFromDirectory(..., includeBaseDirectory: true): every entry under WawConverter/
        std::string prefix = entries.front().name.substr(0, entries.front().name.find('/') + 1);
        for (const auto& entry : entries)
            if (prefix.empty() || entry.name.compare(0, prefix.size(), prefix) != 0)
            {
                prefix.clear();
                break;
            }
        for (const auto& entry : entries)
        {
            std::string name = entry.name.substr(prefix.size());
            for (auto& c : name)
                if (c == '\\')
                    c = '/';
            if (name.empty())
                continue;
            const auto relative = files::FromUtf8(name);
            if (relative.is_absolute() || relative.has_root_name() || name.find(':') != std::string::npos)
                throw std::runtime_error("the package holds an unsafe path: " + entry.name);
            for (const auto& part : relative)
                if (part == "..")
                    throw std::runtime_error("the package holds an unsafe path: " + entry.name);
            if (entry.IsDir())
                fs::create_directories(folder / relative);
            else
                files::WriteBytes(folder / relative, archive.Read(entry));
        }
        if (!Exists(folder / "B2W.exe") || !Exists(folder / "B2WUpdate.exe"))
            throw std::runtime_error("the package has no B2W.exe or B2WUpdate.exe");
        if (!commit.empty())
        {
            std::string info;
            files::ReadBytes(folder / "build-info.json", info);
            std::string found;
            try
            {
                found = Text(util::Json::parse(info), "commit");
            }
            catch (const std::exception&)
            {
            }
            if (found != commit)
                throw std::runtime_error("the package is build " + (found.empty() ? std::string("(unknown)") : found.substr(0, 12)) +
                                         ", not the channel's " + commit.substr(0, 12));
        }
    }

    std::optional<std::string> FolderLabel(const fs::path& folder)
    {
        try
        {
            const auto data = util::Json::parse(files::ReadText(folder / "build-info.json"));
            auto label = Text(data, "label");
            if (label.empty())
                label = "version " + Text(data, "version");
            return label;
        }
        catch (const std::exception&)
        {
            return std::nullopt;
        }
    }

    bool CanWriteBeside(const fs::path& install, std::string& reason)
    {
        const auto probe = Sibling(install, (L".write-test-" + std::to_wstring(GetCurrentProcessId())).c_str());
        std::error_code error;
        if (fs::create_directory(probe, error) && !error)
        {
            fs::remove(probe, error);
            return true;
        }
        reason = "B2W cannot write next to its folder (" + files::Utf8(install.parent_path()) +
                 "). Move the WawConverter folder somewhere you own (Documents, Desktop) or download the new build by hand.";
        return false;
    }

    void Swap(const fs::path& install, const fs::path& incoming, const std::function<void(const std::string&)>& log)
    {
        const auto aside = Sibling(install, L".swap");
        const auto previous = PreviousFolder(install);
        std::error_code error;
        // an earlier swap that stopped half way: put the build back first
        if (!Exists(install) && Exists(aside))
        {
            log("Restoring " + files::Utf8(install) + " from an interrupted update.");
            Move(aside, install, log);
        }
        else if (Exists(aside))
            fs::remove_all(aside, error);
        if (!Exists(incoming))
            throw std::runtime_error("the new build folder is missing: " + files::Utf8(incoming));

        log("Moving " + files::Utf8(install) + " aside.");
        Move(install, aside, log);
        try
        {
            log("Moving " + files::Utf8(incoming) + " into its place.");
            Move(incoming, install, log, 10);
        }
        catch (...)
        {
            log("Putting the old build back.");
            Move(aside, install, log);
            throw;
        }

        // the user's files and the Linux launchers live beside the package's own files: keep them
        const auto packaged = PackageFiles(aside);
        for (const auto& entry : fs::directory_iterator(aside, error))
        {
            const auto name = entry.path().filename();
            if (Exists(install / name) || packaged.contains(Lower(files::Utf8(name))))
                continue;
            log("Keeping " + files::Utf8(name) + ".");
            try
            {
                Move(entry.path(), install / name, log, 5);
            }
            catch (const std::exception& e)
            {
                log(std::string("Warning: ") + e.what() + " (it stays in " + files::Utf8(previous) + ")");
            }
        }

        if (Exists(previous))
        {
            log("Removing the build before last (" + files::Utf8(previous) + ").");
            fs::remove_all(previous, error);
            if (error)
                log("Warning: could not remove " + files::Utf8(previous) + ": " + error.message());
        }
        if (!Exists(previous))
            Move(aside, previous, log, 10);
        else
            log("Warning: the old build stays in " + files::Utf8(aside) + ".");
    }

    void LaunchUpdater(const fs::path& updater, const fs::path& install, const fs::path& incoming)
    {
        const auto folder = UpdatesDirectory();
        fs::create_directories(folder);
        auto copy = folder / "B2WUpdate.exe";
        std::error_code error;
        fs::copy_file(updater, copy, fs::copy_options::overwrite_existing, error);
        if (error) // a previous updater still closing: use another name
        {
            copy = folder / ("B2WUpdate-" + std::to_string(GetCurrentProcessId()) + ".exe");
            fs::copy_file(updater, copy, fs::copy_options::overwrite_existing);
        }
        std::wstring command = L"\"" + copy.wstring() + L"\" --install \"" + install.wstring() + L"\" --incoming \"" + incoming.wstring() + L"\" --wait " +
                               std::to_wstring(GetCurrentProcessId());
        STARTUPINFOW startup{sizeof startup};
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(copy.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &startup, &process))
            throw std::runtime_error(LastError("cannot start the updater"));
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
} // namespace w2b::launcher::update
