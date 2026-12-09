// t6bridge.stage_bridge: the level script T6 runs (the map's own main()), the
// animtrees its script models play, the perk table.
#include "hooks_stage.h"

#include "gsc/port/api.h"
#include "gsc/port/generators.h"
#include "gsc/port/support.h"
#include "extract/cache.h"
#include "modutil.h"

namespace w2b::pipeline
{
    using util::Json;
    namespace port = gsc::port;

    StepReport HookMapScripts(const MapHookRequest& request)
    {
        const auto& projectRoot = request.projectRoot;
        const auto& project = request.project;
        const bool stockPerks = request.stockPerks;
        port::SetCompatDir(extract::ResourceRoot() / "src/waw2bo2/compat");
        StepReport report;
        auto& warnings = report.warnings;
        auto& errors = report.errors;
        const auto mainGsc = projectRoot / "maps" / "mp" / files::FromUtf8(project + ".gsc");
        if (request.scripts)
        {
            try
            {
                port::WriteLevelEntry(mainGsc, projectRoot, request.mapName, request.stagedAnimtrees);
                port::WriteLinkerRequiredScripts(projectRoot, project);
                if (stockPerks)
                    errors.push_back("scripts: BO2_STOCK_PERKS is not supported while the map's own framework runs");
                const auto perks = port::perktable::Stage(projectRoot);
                report.Add("emulated_perks", perks);
                if (perks.contains("error"))
                    warnings.push_back("PERK_TABLE_UNAVAILABLE " + perks["error"].get<std::string>());
                else if (!perks["emulated"].empty())
                    warnings.push_back("EMULATED_PERKS " + mod::Join(perks["emulated"].get<std::vector<std::string>>(), ", ") +
                                       ": the map's perk names T6's perk table lacks; kept in a script-side table");
            }
            catch (const fs::filesystem_error&)
            {
                throw;
            }
            catch (const std::runtime_error& exc)
            {
                errors.push_back(std::string("scripts: ") + exc.what());
            }
        }
        return report;
    }
} // namespace w2b::pipeline
