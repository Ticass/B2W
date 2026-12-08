#pragma once
// Port of diagnostics.create_bundle: a local support ZIP with the failure
// context, never game assets or source archives.

#include "settings.h"

namespace w2b::launcher
{
    fs::path CreateBundle(const Settings& settings, const std::string& console, const std::string& error = "");
    // the converter version shown in bundles and the About box
    const char* Version();
    // which build this is: "Test build #212", "Nightly 2026-11-27", "Stable 0.2.16", or "Local build 0.2.16"
    std::string BuildLabel();
    // the release channel this build was published on: "stable", "nightly", "test", or "local"
    std::string BuildChannel();
    // the full source commit CI built, empty for a local build
    std::string BuildCommit();
} // namespace w2b::launcher
