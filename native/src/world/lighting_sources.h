#pragma once
// The WaW lighting a map compiled into its GfxWorld (the T4 dumper's
// waw2bo2/<map>.lighting.json, version 2), and the parts of it the T6 world
// does not receive yet. Each gap is a build warning: no lighting is dropped
// without a report.

#include "core/text.h"
#include "world/geometry_math.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace w2b::world
{
    inline constexpr long long WAW_LIGHTING_VERSION = 2;

    // SunLightParseParams
    struct WawSunParse
    {
        std::string name;
        double ambientScale = 0, diffuseFraction = 0, sunLight = 0, treeScatterIntensity = 0, treeScatterAmount = 0;
        Vec3 ambientColor{}, sunColor{}, diffuseColor{}, angles{};
        bool diffuseColorHasBeenSet = false;
    };

    // GfxLightCorona
    struct WawCorona
    {
        Vec3 origin{}, color{};
        double radius = 0, intensity = 0;
    };

    // sunflare_t (materials by name)
    struct WawSunFlare
    {
        bool hasValidData = false;
        std::string spriteMaterial, flareMaterial;
    };

    // outdoorLookupMatrix and outdoorImage
    struct WawOutdoor
    {
        std::array<std::array<double, 4>, 4> lookupMatrix{};
        std::string image;
    };

    struct WawLighting
    {
        WawSunParse sun;
        Vec3 sunColorFromBsp{};
        std::vector<WawCorona> coronas;
        WawSunFlare sunFlare;
        WawOutdoor outdoor;
        std::vector<std::uint32_t> smodelGroundLighting; // GfxStaticModelInst::groundLighting, packed
    };

    // throws when the document is not a version 2 dump (an older dump drops lighting: extract the map again)
    WawLighting WawLightingFromJson(const util::Json& data);
    WawLighting ReadWawLighting(const std::filesystem::path& path);
    // a corona as the dump writes it
    void to_json(util::Json& out, const WawCorona& corona);

    // one UNSUPPORTED_LIGHTING / BO2_FALLBACK warning per part of the WaW lighting the T6 world does not receive
    std::vector<std::string> LightingGaps(const WawLighting& lighting);
} // namespace w2b::world
