#include "stock_shaders.h"

#include "core/files.h"

namespace w2b::pipeline
{
    namespace fs = std::filesystem;
    using util::Json;

    namespace
    {
        const fs::path REPORT = "content_source/shaders/stock_passes.json";

        // the runtime ran on the material: its report carries the pass audit
        bool Audited(const MaterialRecord& material)
        {
            return material.shaderRuntime.is_object() && material.shaderRuntime.contains("stock_passes");
        }

        Json Entry(const MaterialRecord& material)
        {
            const auto& runtime = material.shaderRuntime;
            return Json{{"material", material.name},
                        {"source", material.WawName()},
                        {"techset", material.t6Techset},
                        {"stock_passes", runtime.at("stock_passes")},
                        {"unsupported", runtime.value("unsupported", Json::array())}};
        }

        Json UnboundEntry(const MaterialRecord& material)
        {
            return Json{{"material", material.name}, {"source", material.WawName()}, {"techset", material.t6Techset}};
        }
    } // namespace

    StockShaderSummary WriteStockShaderReport(const std::vector<MaterialRecord>& materials, const fs::path& projectRoot)
    {
        StockShaderSummary summary;
        Json listed = Json::array(), unbound = Json::array();
        for (const auto& material : materials)
        {
            if (!Audited(material))
            {
                unbound.push_back(UnboundEntry(material));
                ++summary.unbound;
                continue;
            }
            const auto passes = static_cast<long long>(material.shaderRuntime.at("stock_passes").size());
            if (!passes)
                continue;
            listed.push_back(Entry(material));
            ++summary.materials;
            summary.passes += passes;
        }
        files::WriteText(projectRoot / REPORT, util::JsonDumps(Json{{"materials", listed}, {"unbound", unbound}}, 2) + "\n");
        return summary;
    }

    std::optional<std::string> StockShaderWarning(const StockShaderSummary& summary)
    {
        if (!summary.passes && !summary.unbound)
            return std::nullopt;
        return "BO2_STOCK_SHADER " + std::to_string(summary.passes) + " passes in " + std::to_string(summary.materials) +
               " converted materials still draw with BO2 programs, and " + std::to_string(summary.unbound) +
               " materials keep their whole BO2 donor technique set: listed with reasons in " + REPORT.generic_string();
    }
} // namespace w2b::pipeline
