#pragma once
// t6bridge.stage_bridge, the client scripts: the environment script (native
// flame pools for carried gas weapons, the tesla client), the BO2 client
// main's hooks and the map's own client main (clientport.finish_map_client).

#include "core/text.h"

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace w2b::pipeline
{
    struct ClientFinishRequest
    {
        std::filesystem::path projectRoot;
        std::string project;
        std::vector<std::filesystem::path> roots;
        std::map<std::string, std::string> fxTable;
        std::set<std::string> soundNames;
        bool characters = false;
        util::Json mapClient; // the scripts report's client section, null without map client scripts
        std::string wawMap;   // the WaW map's name, which its scripts read as mapname
    };

    struct ClientFinish
    {
        std::vector<std::string> warnings;
        util::Json mapClient; // the client section as the map client hook left it
    };

    // The client mains: environment script, Tesla, characters and the map's own client main.
    // Throws StepError("ValueError") when the BO2 client main has no waitforclient( 0 ).
    ClientFinish FinishClientScripts(const ClientFinishRequest& request);

    // The T4 sound driver's bus names (sound_ir/driver_globals.json) in index order, up to the
    // first unnamed slot: what T4's GetBusCount counts and GetBusName returns.
    std::vector<std::string> WawBusNames(const std::filesystem::path& driverGlobals);
} // namespace w2b::pipeline
