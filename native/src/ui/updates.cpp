// Launcher updates: checking the selected release channel, downloading and
// staging its build, and handing over to B2WUpdate.exe (launcher/update.h).
#include "app.h"

#include "core/files.h"
#include "core/text.h"
#include "shell.h"

namespace w2b::ui
{
    namespace l = launcher;
    namespace u = launcher::update;

    void App::InitUpdates()
    {
        installedBuild = u::CurrentInstall();
        updatePrefs = u::Preferences::Load();
        if (installedBuild.updatable)
            previousLabel = u::FolderLabel(u::PreviousFolder(installedBuild.folder));

        // what the last update or rollback did, once
        const auto result = u::ResultFile();
        try
        {
            const auto data = util::Json::parse(files::ReadText(result));
            const bool ok = data.value("ok", false);
            Log(ok ? "Update: " + data.value("message", std::string()) : "Update failed: " + data.value("message", std::string()) + " Details: " +
                                                                              files::Utf8(u::UpdatesDirectory() / "update.log"),
                ok ? Tag::Success : Tag::Error);
        }
        catch (const std::exception&)
        {
        }
        std::error_code error;
        fs::remove(result, error);
        // a download that never reached the updater
        if (installedBuild.updatable)
            fs::remove_all(u::StagingFolder(installedBuild.folder), error);

        if (installedBuild.updatable && updatePrefs.checkOnStart)
            CheckForUpdates(false);
    }

    void App::StopUpdates()
    {
        updateCancel = true;
        if (updateWorker.joinable())
            updateWorker.join();
    }

    void App::CheckForUpdates(const bool manual)
    {
        using Phase = UpdateState::Phase;
        if (updateRunning)
            return;
        if (updateWorker.joinable())
            updateWorker.join();
        const auto channel = u::SelectedChannel(updatePrefs, installedBuild);
        {
            std::lock_guard lock(updateMutex);
            update = UpdateState();
            update.phase = Phase::Checking;
            update.manual = manual;
            update.message = "Checking the " + u::ChannelName(channel) + " channel\xE2\x80\xA6";
        }
        if (manual)
            bannerHidden = false;
        updateRunning = true;
        updateCancel = false;
        updateWorker = std::thread(
            [this, channel, manual]
            {
                UpdateState result;
                result.manual = manual;
                try
                {
                    auto build = u::ParseBuild(u::HttpGet(u::ChannelUrl(channel)));
                    result.offer = u::Compare(installedBuild, build);
                    if (result.offer == u::Offer::None)
                    {
                        result.phase = Phase::Current;
                        result.message = "You have the newest " + u::ChannelName(channel) + " build (" + build.label + ").";
                    }
                    else
                    {
                        result.phase = Phase::Available;
                        result.message = build.label + " is available on the " + u::ChannelName(channel) + " channel.";
                    }
                    result.build = std::move(build);
                }
                catch (const std::exception& e)
                {
                    result.phase = Phase::Failed;
                    result.message = std::string("Could not check for updates: ") + e.what();
                }
                {
                    std::lock_guard lock(updateMutex);
                    update = std::move(result);
                }
                updateRunning = false;
                PostMessageW(window, WM_NULL, 0, 0);
            });
    }

    void App::StartUpdate()
    {
        using Phase = UpdateState::Phase;
        std::optional<u::Build> build;
        {
            std::lock_guard lock(updateMutex);
            build = update.build;
        }
        if (!build || updateRunning)
            return;
        if (busy)
        {
            shell::Info(window, "Update", "Wait for the current build to finish, then update.");
            return;
        }
        std::string reason = installedBuild.reason;
        if (!installedBuild.updatable || !u::CanWriteBeside(installedBuild.folder, reason))
        {
            if (shell::AskYesNo(window, "Update", reason + "\n\nOpen the release page to download " + build->label + "?"))
                shell::Open(build->notesUrl);
            return;
        }
        if (updateWorker.joinable())
            updateWorker.join();
        {
            std::lock_guard lock(updateMutex);
            update.phase = Phase::Downloading;
            update.applying = true;
            update.done = 0;
            update.total = build->windows.size;
            update.message = "Downloading " + build->label + "\xE2\x80\xA6";
        }
        Log("Downloading " + build->label + " from " + build->windows.url, Tag::Info);
        updateRunning = true;
        updateCancel = false;
        updateWorker = std::thread(
            [this, build = *build]
            {
                const auto zip = u::UpdatesDirectory() / (build.tag.empty() ? std::string("update.zip") : build.tag + "-" + build.windows.name);
                std::error_code error;
                try
                {
                    u::Download(build.windows, zip,
                                [this](const uint64_t done, const uint64_t total)
                                {
                                    {
                                        std::lock_guard lock(updateMutex);
                                        update.done = done;
                                        update.total = total;
                                    }
                                    return !updateCancel.load();
                                });
                    {
                        std::lock_guard lock(updateMutex);
                        update.phase = Phase::Installing;
                        update.message = "Unpacking " + build.label + "\xE2\x80\xA6";
                    }
                    u::Stage(zip, u::StagingFolder(installedBuild.folder), build.commit);
                    fs::remove(zip, error);
                    std::lock_guard lock(updateMutex);
                    update.phase = Phase::Ready;
                    update.message = build.label + " is ready. B2W restarts to finish the update.";
                }
                catch (const std::exception& e)
                {
                    fs::remove(zip, error);
                    fs::remove_all(u::StagingFolder(installedBuild.folder), error);
                    std::lock_guard lock(updateMutex);
                    const bool cancelled = updateCancel.load();
                    update.phase = cancelled ? Phase::Available : Phase::Failed;
                    update.message = cancelled ? build.label + " is available." : std::string("The update failed: ") + e.what();
                }
                updateRunning = false;
                PostMessageW(window, WM_NULL, 0, 0);
            });
    }

    void App::CancelUpdate()
    {
        updateCancel = true;
    }

    void App::PollUpdate()
    {
        using Phase = UpdateState::Phase;
        UpdateState state;
        {
            std::lock_guard lock(updateMutex);
            if (update.phase != Phase::Ready && !(update.phase == Phase::Failed && update.applying))
                return;
            state = update;
        }
        if (state.phase == Phase::Failed)
        {
            Log(state.message, Tag::Error);
            std::lock_guard lock(updateMutex);
            update.applying = false;
            return;
        }
        if (updaterStarted)
            return;
        const auto staged = u::StagingFolder(installedBuild.folder);
        try
        {
            u::LaunchUpdater(staged / "B2WUpdate.exe", installedBuild.folder, staged);
        }
        catch (const std::exception& e)
        {
            std::lock_guard lock(updateMutex);
            update.phase = Phase::Failed;
            update.message = std::string("The update failed: ") + e.what();
            return;
        }
        updaterStarted = true;
        Log("Installing " + (state.build ? state.build->label : std::string("the update")) + "; B2W restarts.", Tag::Info);
        PostMessageW(window, WM_CLOSE, 0, 0);
    }

    void App::RollBack()
    {
        if (!previousLabel || updateRunning)
            return;
        if (busy)
        {
            shell::Info(window, "Roll back", "Wait for the current build to finish first.");
            return;
        }
        if (!shell::AskYesNo(window, "Roll back",
                             "Go back to " + *previousLabel + "? B2W closes and starts again in that build. " + installedBuild.label +
                                 " is kept, so you can return to it the same way."))
            return;
        try
        {
            u::LaunchUpdater(installedBuild.folder / "B2WUpdate.exe", installedBuild.folder, u::PreviousFolder(installedBuild.folder));
        }
        catch (const std::exception& e)
        {
            shell::Error(window, "Roll back", e.what());
            return;
        }
        updaterStarted = true;
        PostMessageW(window, WM_CLOSE, 0, 0);
    }
} // namespace w2b::ui
