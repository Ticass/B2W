// B2WUpdate.exe: replaces the portable WawConverter folder once B2W has exited.
//
//     B2WUpdate.exe --install <folder> --incoming <folder> --wait <B2W process id>
//
// B2W stages the next build beside its folder (<folder>.new) or names the
// previous one (<folder>.previous, a rollback), copies this program out of the
// folder it replaces, starts it and exits. The swap is update::Swap; the
// result goes to %LOCALAPPDATA%\WawConverter\updates (update.log and
// last-update.json, which B2W reports on its next start), and B2W starts again.
#include "launcher/update.h"

#include "core/files.h"
#include "core/text.h"

#include <windows.h>

#include <chrono>
#include <ctime>
#include <fstream>
#include <string>

namespace
{
    namespace fs = std::filesystem;
    namespace u = w2b::launcher::update;

    std::ofstream logFile;

    void Log(const std::string& line)
    {
        const auto now = std::time(nullptr);
        char stamp[32];
        tm local{};
        localtime_s(&local, &now);
        std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &local);
        logFile << stamp << "  " << line << "\n";
        logFile.flush();
    }

    std::wstring Wide(const std::string& utf8)
    {
        const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
        std::wstring out(static_cast<size_t>(size), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), size);
        return out;
    }

    void Relaunch(const fs::path& install)
    {
        const auto exe = install / "B2W.exe";
        std::wstring command = L"\"" + exe.wstring() + L"\"";
        STARTUPINFOW startup{sizeof startup};
        PROCESS_INFORMATION process{};
        if (CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, install.c_str(), &startup, &process))
        {
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            Log("Started " + w2b::files::Utf8(exe) + ".");
        }
        else
            Log("Could not start " + w2b::files::Utf8(exe) + " (Windows error " + std::to_string(GetLastError()) + ").");
    }

    void Result(bool ok, const std::string& message, const fs::path& install)
    {
        w2b::util::Json data = w2b::util::Json::object();
        data["ok"] = ok;
        data["message"] = message;
        data["label"] = u::FolderLabel(install).value_or("");
        try
        {
            w2b::files::WriteText(u::ResultFile(), w2b::util::JsonDumps(data, 2));
        }
        catch (const std::exception&)
        {
        }
    }
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    fs::path install, incoming;
    DWORD wait = 0;
    for (int i = 1; i + 1 < __argc; i++)
    {
        const std::wstring name = __wargv[i];
        if (name == L"--install")
            install = __wargv[++i];
        else if (name == L"--incoming")
            incoming = __wargv[++i];
        else if (name == L"--wait")
            wait = static_cast<DWORD>(_wtoi(__wargv[++i]));
    }
    std::error_code error;
    fs::create_directories(u::UpdatesDirectory(), error);
    logFile.open(u::UpdatesDirectory() / "update.log", std::ios::app);
    if (install.empty() || incoming.empty())
    {
        MessageBoxW(nullptr, L"B2WUpdate is started by the B2W launcher (Help > Check for updates).", L"B2W updater", MB_ICONINFORMATION);
        return 2;
    }
    Log("Update of " + w2b::files::Utf8(install) + " from " + w2b::files::Utf8(incoming) + ".");

    if (wait)
        if (const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, wait))
        {
            Log("Waiting for B2W (process " + std::to_string(wait) + ") to exit.");
            if (WaitForSingleObject(process, 120000) == WAIT_TIMEOUT)
                Log("B2W is still running after two minutes; trying anyway.");
            CloseHandle(process);
        }

    try
    {
        u::Swap(install, incoming, Log);
        const auto label = u::FolderLabel(install).value_or("the new build");
        Log("Done: " + label + " is installed; the build before it is in " + w2b::files::Utf8(u::PreviousFolder(install)) + ".");
        Result(true, "Now running " + label + ".", install);
    }
    catch (const std::exception& e)
    {
        Log(std::string("Failed: ") + e.what());
        Result(false, e.what(), install);
        MessageBoxW(nullptr, Wide(std::string("The update could not be installed; your build is unchanged.\n\n") + e.what()).c_str(), L"B2W updater",
                    MB_ICONWARNING);
    }
    Relaunch(install);
    return 0;
}
