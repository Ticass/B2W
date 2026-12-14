#include "world/lighting_sources.h"

#include "core/files.h"

#include <algorithm>
#include <format>
#include <functional>
#include <optional>
#include <stdexcept>

namespace w2b::world
{
    using util::Json;

    namespace
    {
        WawSunParse SunFromJson(const Json& data)
        {
            WawSunParse sun;
            sun.name = data.value("name", std::string());
            sun.ambientScale = data.at("ambientScale").get<double>();
            sun.diffuseFraction = data.at("diffuseFraction").get<double>();
            sun.sunLight = data.at("sunLight").get<double>();
            sun.treeScatterIntensity = data.at("treeScatterIntensity").get<double>();
            sun.treeScatterAmount = data.at("treeScatterAmount").get<double>();
            sun.ambientColor = data.at("ambientColor").get<Vec3>();
            sun.sunColor = data.at("sunColor").get<Vec3>();
            sun.diffuseColor = data.at("diffuseColor").get<Vec3>();
            sun.angles = data.at("angles").get<Vec3>();
            sun.diffuseColorHasBeenSet = data.at("diffuseColorHasBeenSet").get<bool>();
            return sun;
        }

        WawCorona CoronaFromJson(const Json& data)
        {
            return WawCorona{data.at("origin").get<Vec3>(), data.at("color").get<Vec3>(), data.at("radius").get<double>(), data.at("intensity").get<double>()};
        }

        WawSunFlare SunFlareFromJson(const Json& data)
        {
            return WawSunFlare{data.at("hasValidData").get<bool>(), data.at("spriteMaterial").get<std::string>(), data.at("flareMaterial").get<std::string>()};
        }

        WawOutdoor OutdoorFromJson(const Json& data)
        {
            return WawOutdoor{data.at("lookupMatrix").get<std::array<std::array<double, 4>, 4>>(), data.at("image").get<std::string>()};
        }

        std::string Text(const Vec3& v)
        {
            return std::format("({}, {}, {})", v[0], v[1], v[2]);
        }

        using Gap = std::function<std::optional<std::string>(const WawLighting&)>;

        std::optional<std::string> CoronaGap(const WawLighting& lighting)
        {
            if (lighting.coronas.empty())
                return std::nullopt;
            return std::format("UNSUPPORTED_LIGHTING coronas: {} WaW coronas are not linked; T6 draws coronas with the world's corona material, "
                               "and the material T4 draws them with is not identified yet",
                               lighting.coronas.size());
        }

        std::optional<std::string> SunFlareGap(const WawLighting& lighting)
        {
            const auto& flare = lighting.sunFlare;
            if (!flare.hasValidData)
                return std::nullopt;
            return std::format("UNSUPPORTED_LIGHTING sun flare: the WaW sun sprite ({}) and flare ({}) are not linked; the T6 world has no sun flare",
                               flare.spriteMaterial, flare.flareMaterial);
        }

        std::optional<std::string> OutdoorGap(const WawLighting& lighting)
        {
            const auto& image = lighting.outdoor.image;
            if (image.empty())
                return std::nullopt;
            return "BO2_FALLBACK image " + image + " -> $outdoor: the T6 world links BO2's outdoor image over the world bounds, not the WaW map's "
                   "compiled outdoor volume and its lookup matrix";
        }

        std::optional<std::string> DiffuseColorGap(const WawLighting& lighting)
        {
            const auto& sun = lighting.sun;
            if (!sun.diffuseColorHasBeenSet)
                return std::nullopt;
            return "UNSUPPORTED_LIGHTING sun diffuseColor: the map sets " + Text(sun.diffuseColor) + "; the T6 sun is formed from sunColor only";
        }

        std::optional<std::string> TreeScatterGap(const WawLighting& lighting)
        {
            const auto& sun = lighting.sun;
            if (sun.treeScatterIntensity == 0 && sun.treeScatterAmount == 0)
                return std::nullopt;
            return std::format("UNSUPPORTED_LIGHTING tree scatter: intensity {}, amount {} have no T6 sun field", sun.treeScatterIntensity, sun.treeScatterAmount);
        }

        std::optional<std::string> SunColorFromBspGap(const WawLighting& lighting)
        {
            if (lighting.sunColorFromBsp == lighting.sun.sunColor)
                return std::nullopt;
            return "UNSUPPORTED_LIGHTING sunColorFromBsp: " + Text(lighting.sunColorFromBsp) + " differs from the sun colour " + Text(lighting.sun.sunColor) +
                   " the T6 sun is formed from";
        }

        std::optional<std::string> GroundLightingGap(const WawLighting& lighting)
        {
            const auto& colors = lighting.smodelGroundLighting;
            const auto set = std::ranges::count_if(colors, [](const std::uint32_t packed) { return packed != 0; });
            if (!set)
                return std::nullopt;
            return std::format("UNSUPPORTED_LIGHTING static model ground lighting: {} of {} static models carry a compiled WaW ground colour the T6 world "
                               "does not receive; their T6 lighting is baked from the WaW light grid",
                               set, colors.size());
        }

        const std::vector<Gap>& Gaps()
        {
            static const std::vector<Gap> gaps{CoronaGap, SunFlareGap, OutdoorGap, DiffuseColorGap, TreeScatterGap, SunColorFromBspGap, GroundLightingGap};
            return gaps;
        }
    } // namespace

    WawLighting WawLightingFromJson(const Json& data)
    {
        const auto version = data.value("_version", 1LL);
        if (version != WAW_LIGHTING_VERSION)
            throw std::runtime_error(std::format("WaW lighting dump version {}, the converter reads version {}: extract the map again", version,
                                                 WAW_LIGHTING_VERSION));
        WawLighting lighting;
        lighting.sun = SunFromJson(data.at("sun"));
        lighting.sunColorFromBsp = data.at("sunColorFromBsp").get<Vec3>();
        for (const auto& corona : data.at("coronas"))
            lighting.coronas.push_back(CoronaFromJson(corona));
        lighting.sunFlare = SunFlareFromJson(data.at("sunFlare"));
        lighting.outdoor = OutdoorFromJson(data.at("outdoor"));
        lighting.smodelGroundLighting = data.at("smodelGroundLighting").get<std::vector<std::uint32_t>>();
        return lighting;
    }

    WawLighting ReadWawLighting(const std::filesystem::path& path)
    {
        return WawLightingFromJson(Json::parse(files::ReadText(path)));
    }

    std::vector<std::string> LightingGaps(const WawLighting& lighting)
    {
        std::vector<std::string> found;
        for (const auto& gap : Gaps())
            if (auto warning = gap(lighting))
                found.push_back(std::move(*warning));
        return found;
    }
} // namespace w2b::world
