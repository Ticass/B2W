#pragma once

#include "core/text.h"

#include <filesystem>
#include <optional>

namespace w2b::gsc::port
{
    namespace fs = std::filesystem;

    struct ScriptTemplate
    {
        fs::path root;
        std::string name;
    };

    struct StageDiagnostics
    {
        std::vector<std::string> errors, warnings;
    };

    void StageTemplateScripts(const fs::path& root, std::string_view project, const ScriptTemplate& source,
                              StageDiagnostics& diagnostics);
    void StageRequiredScripts(const fs::path& root, std::string_view project, const std::optional<ScriptTemplate>& source,
                              StageDiagnostics& diagnostics);
    void StageScriptRawfiles(const fs::path& root, const std::optional<fs::path>& bo2, StageDiagnostics& diagnostics);
    std::vector<std::string> MapScripts(const fs::path& root, std::string_view project);
    // Rawfiles for active animtree directives retained in the emitted WaW scripts.
    std::vector<std::string> StageImportedScriptAnimtrees(const fs::path& root, const fs::path& bo2,
                                                         const std::vector<std::string>& scripts, std::string_view manifest,
                                                         StageDiagnostics& diagnostics);
    void RewriteTemplateReferences(const fs::path& root, std::string_view project, StageDiagnostics& diagnostics);
}
