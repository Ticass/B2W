#pragma once
// The WaW coronas a map compiled into its GfxWorld, staged for the T6 linker.
//
// T4 and T6 draw them with the same code (t4sp.exe sub_725F40, t6zm.exe sub_7391B0): the same fade,
// occlusion queries and colour. T4 takes the material "light_corona" by name (0x82ADA0); T6 takes the
// world's coronaMaterial and only without one BO2's own "light_corona" (0x739267, 0x739271). So the
// converted WaW material goes on the world.

#include "world/lighting_sources.h"

#include <filesystem>
#include <vector>

namespace w2b::pipeline
{
    inline constexpr const char* WAW_CORONA_MATERIAL = "light_corona";
    inline constexpr const char* CORONA_MATERIAL = "waw/light_corona";

    // the coronas of a <map>.lighting.json; none without the file (the lighting pass reports it missing)
    std::vector<world::WawCorona> ReadCoronas(const std::filesystem::path& lightingFile);

    // BSP/coronas.json for GfxWorldLinker::LoadCoronas
    void WriteCoronas(const std::filesystem::path& projectRoot, const std::vector<world::WawCorona>& coronas);
} // namespace w2b::pipeline
