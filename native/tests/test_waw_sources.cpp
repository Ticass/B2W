// The WaW technique set and lighting dumps read every field the T4 dumper
// writes, the stock BO2 pass audit finds the passes no WaW program replaced,
// and the lighting the T6 world does not receive is reported.
#include "core/files.h"
#include "pipeline/corona_stage.h"
#include "pipeline/stock_shaders.h"
#include "shaders/stock_passes.h"
#include "shaders/techsets.h"
#include "world/lighting_sources.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>

namespace
{
    using w2b::util::Json;

    Json WawPassJson()
    {
        Json routing = Json::array();
        for (int i = 0; i < 16; ++i)
            routing.push_back(Json{{"source", i < 2 ? i : 0}, {"dest", i < 2 ? i + 1 : 0}});
        const auto nan = std::bit_cast<std::uint32_t>(std::nanf(""));
        const auto negativeZero = std::bit_cast<std::uint32_t>(-0.0f);
        const auto third = std::bit_cast<std::uint32_t>(1.0f / 3.0f);
        return Json{{"pixelShader", "l_sm_r0c0"},
                    {"vertexShader", "l_sm_r0c0"},
                    {"pixelProgram", {{"name", "l_sm_r0c0"}, {"programSize", 120}, {"loadForRenderer", 1}}},
                    {"vertexProgram", {{"name", "l_sm_r0c0"}, {"programSize", 96}, {"loadForRenderer", 1}}},
                    {"vertexDecl", {{"streamCount", 2}, {"hasOptionalSource", true}, {"isLoaded", false}, {"routing", routing}}},
                    {"perPrimArgCount", 1},
                    {"perObjArgCount", 0},
                    {"stableArgCount", 1},
                    {"customSamplerFlags", 3},
                    {"args",
                     Json::array({Json{{"type", 3}, {"dest", 0}, {"frequency", 0}, {"index", 12}, {"firstRow", 0}, {"rowCount", 4}},
                                  Json{{"type", 7},
                                       {"dest", 5},
                                       {"frequency", 2},
                                       {"literal", Json::array({nullptr, -0.0, 0.333333343267, 1.0})},
                                       {"literalBits", Json::array({nan, negativeZero, third, 0x3F800000u})}}})}};
    }

    Json WawSetJson(const long long version)
    {
        return Json{{"_version", version},
                    {"name", "mc_l_sm_r0c0"},
                    {"worldVertFormat", 0},
                    {"techniques", Json::array({Json::object(), Json{{"name", "lit"}, {"flags", 0x40}, {"passCount", 1}, {"passes", Json::array({WawPassJson()})}}})}};
    }

    w2b::shaders::T6Technique Technique(const std::string& name, const std::string& vertex, const std::string& pixel)
    {
        w2b::shaders::T6Pass pass;
        pass.vertexShader = vertex;
        pass.pixelShader = pixel;
        return w2b::shaders::T6Technique{0, 1, name, {pass}};
    }

    Json LightingJson()
    {
        return Json{{"_version", 2},
                    {"sun",
                     {{"name", "sun"},
                      {"ambientScale", 0.2},
                      {"diffuseFraction", 0.5},
                      {"sunLight", 1.2},
                      {"treeScatterIntensity", 0.0},
                      {"treeScatterAmount", 0.0},
                      {"ambientColor", {1.0, 1.0, 1.0}},
                      {"sunColor", {1.0, 0.9, 0.8}},
                      {"diffuseColor", {0.0, 0.0, 0.0}},
                      {"angles", {-40.0, 120.0, 0.0}},
                      {"diffuseColorHasBeenSet", false}}},
                    {"sunColorFromBsp", {1.0, 0.9, 0.8}},
                    {"coronas", Json::array()},
                    {"sunFlare", {{"hasValidData", false}, {"spriteMaterial", ""}, {"flareMaterial", ""}}},
                    {"outdoor", {{"lookupMatrix", Json::array({{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}})}, {"image", ""}}},
                    {"smodelGroundLighting", Json::array({0, 0})}};
    }

    bool HasPrefix(const std::vector<std::string>& lines, const std::string& prefix)
    {
        return std::ranges::any_of(lines, [&](const std::string& line) { return line.starts_with(prefix); });
    }
} // namespace

TEST_CASE("a version 2 WaW technique set reads every dumped field", "[techsets]")
{
    const auto set = w2b::shaders::WawTechniqueSetFromJson(WawSetJson(2));
    REQUIRE(set.techniques.size() == 2);
    CHECK_FALSE(set.techniques[0].has_value());
    const auto& technique = *set.techniques[1];
    CHECK(technique.flags == 0x40);
    const auto& pass = technique.passes.at(0);
    REQUIRE(pass.vertexDecl.has_value());
    CHECK(pass.vertexDecl->streamCount == 2);
    CHECK(pass.vertexDecl->hasOptionalSource);
    CHECK(pass.vertexDecl->routing.size() == 16);
    CHECK(pass.vertexDecl->routing[1] == std::pair<long long, long long>{1, 2});
    CHECK(pass.customSamplerFlags == 3);
    CHECK(pass.perPrimArgCount == 1);
    CHECK(pass.stableArgCount == 1);
    REQUIRE(pass.pixelProgram.has_value());
    CHECK(pass.pixelProgram->programSize == 120);
    CHECK(pass.pixelProgram->loadForRenderer == 1);
    CHECK(pass.args[0].index == 12);
    CHECK(pass.args[0].rowCount == 4);
}

TEST_CASE("WaW literal arguments keep their exact bits", "[techsets]")
{
    const auto set = w2b::shaders::WawTechniqueSetFromJson(WawSetJson(2));
    const auto& literal = set.techniques[1]->passes[0].args[1].literal.value();
    REQUIRE(literal.size() == 4);
    CHECK(std::isnan(literal[0]));
    CHECK(std::signbit(literal[1]));
    CHECK(literal[1] == 0.0);
    CHECK(static_cast<float>(literal[2]) == 1.0f / 3.0f);
    CHECK(literal[3] == 1.0);
}

TEST_CASE("a WaW technique set dumped before version 2 is refused", "[techsets]")
{
    CHECK_THROWS_WITH(w2b::shaders::WawTechniqueSetFromJson(WawSetJson(1)), Catch::Matchers::ContainsSubstring("extract the map again"));
}

TEST_CASE("the stock pass audit lists every drawn pass that runs a BO2 program", "[techsets]")
{
    w2b::shaders::T6TechniqueSet set;
    set.techniques.resize(0x20);
    set.techniques[0].technique = Technique("depth", "zprepass", "zprepass");
    set.techniques[4].technique = Technique("lit", "waw/runtime_aa", "waw/runtime_bb");
    set.techniques[5].technique = Technique("lit_sun", "lit_sun", "waw/runtime_cc");
    set.techniques[7].technique = Technique("lit_spot", "waw/runtime_dd", "waw/native_probe_ee");
    set.techniques[0x1C].technique = Technique("fakelight_normal", "fakelight", "fakelight");

    const auto passes = w2b::shaders::StockPasses(set);
    REQUIRE(passes.size() == 3);
    CHECK(passes[0].slot == 0);
    CHECK((passes[0].stockVertex && passes[0].stockPixel));
    CHECK(passes[1].slot == 5);
    CHECK((passes[1].stockVertex && !passes[1].stockPixel));
    CHECK(passes[2].slot == 7);
    CHECK((!passes[2].stockVertex && passes[2].stockPixel)); // an adapted BO2 program is still BO2's
}

TEST_CASE("a build with stock passes or unbound materials warns", "[techsets]")
{
    CHECK_FALSE(w2b::pipeline::StockShaderWarning({}).has_value());
    const auto warning = w2b::pipeline::StockShaderWarning({2, 5, 1});
    REQUIRE(warning.has_value());
    CHECK(warning->starts_with("BO2_STOCK_SHADER 5 passes in 2 converted materials"));
}

TEST_CASE("WaW lighting with nothing the T6 world lacks reports no gap", "[lighting]")
{
    CHECK(w2b::world::LightingGaps(w2b::world::WawLightingFromJson(LightingJson())).empty());
}

TEST_CASE("every part of the WaW lighting the T6 world does not receive is reported", "[lighting]")
{
    auto data = LightingJson();
    data["sunFlare"] = {{"hasValidData", true}, {"spriteMaterial", "sun_sprite"}, {"flareMaterial", "sun_flare"}};
    data["outdoor"]["image"] = "*outdoor";
    data["sun"]["diffuseColorHasBeenSet"] = true;
    data["sun"]["treeScatterAmount"] = 0.5;
    data["sunColorFromBsp"] = {0.5, 0.5, 0.5};
    data["smodelGroundLighting"] = {0xFF808080u, 0};

    const auto gaps = w2b::world::LightingGaps(w2b::world::WawLightingFromJson(data));
    CHECK(gaps.size() == 6);
    CHECK(HasPrefix(gaps, "UNSUPPORTED_LIGHTING sun flare: "));
    CHECK(HasPrefix(gaps, "BO2_FALLBACK image *outdoor -> $outdoor: "));
    CHECK(HasPrefix(gaps, "UNSUPPORTED_LIGHTING sun diffuseColor: "));
    CHECK(HasPrefix(gaps, "UNSUPPORTED_LIGHTING tree scatter: "));
    CHECK(HasPrefix(gaps, "UNSUPPORTED_LIGHTING sunColorFromBsp: "));
    CHECK(HasPrefix(gaps, "UNSUPPORTED_LIGHTING static model ground lighting: 1 of 2 "));
}

TEST_CASE("a WaW lighting dump before version 2 is refused", "[lighting]")
{
    auto data = LightingJson();
    data["_version"] = 1;
    CHECK_THROWS_WITH(w2b::world::WawLightingFromJson(data), Catch::Matchers::ContainsSubstring("extract the map again"));
}

TEST_CASE("WaW coronas are staged with WaW's material for the T6 world", "[lighting]")
{
    const auto root = std::filesystem::temp_directory_path() / "w2b_corona_test";
    std::filesystem::remove_all(root);
    CHECK(w2b::pipeline::ReadCoronas(root / "absent.lighting.json").empty());

    auto data = LightingJson();
    const auto corona = Json{{"origin", {0.0, -8.5, 64.0}}, {"radius", 32.0}, {"color", {1.0, 0.5, 0.0}}, {"intensity", 0.75}};
    data["coronas"].push_back(corona);
    w2b::files::WriteText(root / "map.lighting.json", data.dump());
    w2b::pipeline::WriteCoronas(root, w2b::pipeline::ReadCoronas(root / "map.lighting.json"));

    const auto staged = Json::parse(w2b::files::ReadText(root / "BSP/coronas.json"));
    CHECK(staged["material"] == "waw/light_corona"); // never BO2's light_corona
    CHECK(staged["coronas"] == Json::array({corona}));
    std::filesystem::remove_all(root);
}

TEST_CASE("the stock pass report lists audited passes and unbound materials", "[techsets]")
{
    const auto root = std::filesystem::temp_directory_path() / "w2b_stock_pass_test";
    std::filesystem::remove_all(root);
    const w2b::shaders::StockPass pass{5, "lit_sun", "lit_sun", "waw/runtime_cc", true, false};
    w2b::pipeline::MaterialRecord audited, clean, unbound;
    audited.name = "mc/stone";
    audited.t6Techset = "waw/runtime_set";
    audited.shaderRuntime = Json{{"active", Json::array()}, {"unsupported", Json::array({"no slot 5 program"})}, {"stock_passes", Json::array({pass})}};
    clean.name = "mc/clean";
    clean.shaderRuntime = Json{{"stock_passes", Json::array()}};
    unbound.name = "mc/donor";

    const auto summary = w2b::pipeline::WriteStockShaderReport({audited, clean, unbound}, root);
    CHECK(summary.materials == 1);
    CHECK(summary.passes == 1);
    CHECK(summary.unbound == 1);
    const auto report = Json::parse(w2b::files::ReadText(root / "content_source/shaders/stock_passes.json"));
    REQUIRE(report["materials"].size() == 1);
    const auto& entry = report["materials"][0];
    CHECK(entry["material"] == "mc/stone");
    CHECK(entry["unsupported"] == Json::array({"no slot 5 program"}));
    const auto read = entry["stock_passes"][0].get<w2b::shaders::StockPass>();
    CHECK(read.slot == 5);
    CHECK(read.pixelShader == "waw/runtime_cc");
    CHECK((read.stockVertex && !read.stockPixel));
    CHECK(report["unbound"] == Json::array({Json{{"material", "mc/donor"}, {"source", "mc/donor"}, {"techset", ""}}}));
    std::filesystem::remove_all(root);
}
