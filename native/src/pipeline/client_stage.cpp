// The client scripts of the converted map (see client_stage.h).
#include "client_stage.h"

#include "core/files.h"
#include "extract/cache.h"
#include "finish.h"
#include "gsc/port/api.h"
#include "gsc/port/clientport.h"
#include "modutil.h"
#include "weapons/weapon.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace w2b::pipeline
{
    using mod::IsFile;
    using util::Json;

    namespace
    {
        void ReplaceFirst(std::string& text, const std::string& from, const std::string& to)
        {
            if (const auto at = text.find(from); at != std::string::npos)
                text.replace(at, from.size(), to);
        }

        // t6bridge.flame_environment_source: allocate T6's native flame pools
        // for a carried source gas weapon (never force the enabled dvar)
        std::string FlameEnvironment(std::string source, const fs::path& content)
        {
            const auto runtimeFile = content / "weapons.runtime.json";
            if (!IsFile(runtimeFile))
                return source;
            const auto runtime = mod::Json(runtimeFile);
            for (const auto& name : runtime.value("weapons", Json::array()))
            {
                const auto path = content / "weapons" / files::FromUtf8(runtime.at("table").at(name.get<std::string>()).get<std::string>());
                if (!IsFile(path))
                    continue;
                const auto fields = weapons::ReadInfo(path);
                bool flame = false;
                for (const auto key : weapons::FlameTableKeys)
                    flame = flame || !weapons::Field(fields, key).empty();
                if (weapons::Field(fields, "weaponType") == "gas" && flame)
                {
                    ReplaceFirst(source, "init()\n{", "init()\n{\n    // Allocate native pools; never force the enabled dvar.\n    enableflamesystem();");
                    return source;
                }
            }
            return source;
        }
    } // namespace

    ClientFinish FinishClientScripts(const ClientFinishRequest& request)
    {
        const auto& projectRoot = request.projectRoot;
        const auto& project = request.project;
        const auto& fxTable = request.fxTable;
        const auto& soundNames = request.soundNames;
        const auto compat = extract::ResourceRoot() / "src/waw2bo2/compat";
        gsc::port::SetCompatDir(compat);
        const auto content = projectRoot / "content_source";
        std::map<std::string, std::string> weaponTable;
        if (IsFile(content / "weapons.runtime.json"))
        {
            const auto runtime = mod::Json(content / "weapons.runtime.json"); // items() views into it
            for (const auto& [k, v] : runtime.at("table").items())
                weaponTable[k] = v.get<std::string>();
        }
        std::vector<std::string> warnings;
        const auto environment = FlameEnvironment(files::ReadText(compat / "_waw2bo2_environment.csc"), content);
        files::WriteText(projectRoot / "clientscripts/mp/waw/_waw2bo2_environment.csc", environment);
        // the client level script T6 runs: the map's own client main(), as in WaW
        std::string start = "    // the map ships no client script; T6's client still waits for its local client\n    waitforclient( 0 );\n";
        auto mapClient = request.mapClient;
        if (!mapClient.is_null() && !(mapClient.is_object() && mapClient.empty()))
        {
            start = gsc::port::clientport::FinishMapClient(projectRoot, mapClient, fxTable, weaponTable, soundNames);
            for (const auto& name : mapClient.value("unbound_fx", Json::array()))
                warnings.push_back("CLIENT_FX_UNBOUND " + name.get<std::string>() + ": loaded by the map's client scripts, not converted");
        }
        else
            warnings.push_back("CLIENT_NO_MAP_SCRIPT the map ships no client script: the client level script only waits for its local client");
        files::WriteText(projectRoot / "clientscripts/mp" / files::FromUtf8(project + ".csc"),
                         "// waw2bo2: the client level script T6 runs (generated). WaW starts the client with the\n"
                         "// map's client main(); so does this, after compat's client systems.\nmain()\n{\n"
                         // the WaW map's name, which compat's waw_client_getdvar answers for mapname
                         "    level.waw2bo2_mapname = \"" + request.wawMap + "\";\n"
                         "    clientscripts\\mp\\waw\\_waw2bo2_environment::init();\n"
                         // the map's room, package and music declarations on T6's audio runtime (WriteAmbCsc)
                         "    thread clientscripts\\mp\\" + project + "_amb::main();\n" +
                             start + "}\n");
        return {std::move(warnings), std::move(mapClient)};
    }
} // namespace w2b::pipeline
