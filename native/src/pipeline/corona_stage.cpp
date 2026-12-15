#include "corona_stage.h"

#include "core/files.h"
#include "core/text.h"

namespace w2b::pipeline
{
    namespace fs = std::filesystem;
    using util::Json;

    std::vector<world::WawCorona> ReadCoronas(const fs::path& lightingFile)
    {
        if (!fs::exists(lightingFile))
            return {};
        return world::ReadWawLighting(lightingFile).coronas;
    }

    void WriteCoronas(const fs::path& projectRoot, const std::vector<world::WawCorona>& coronas)
    {
        fs::create_directories(projectRoot / "BSP");
        files::WriteText(projectRoot / "BSP/coronas.json", util::JsonDumps(Json{{"material", CORONA_MATERIAL}, {"coronas", coronas}}, 2) + "\n");
    }
} // namespace w2b::pipeline
