#include "stock_shaders.h"

#include "core/files.h"
#include "shaders/stock_passes.h"

namespace w2b::pipeline
{
    namespace fs = std::filesystem;
    using util::Json;

    namespace
    {
        const fs::path REPORT = "content_source/shaders/stock_passes.json";

        // a converted material's pass audit, read once from its shader runtime report
        struct MaterialAudit
        {
            std::string material, source, techset;
            std::optional<std::vector<shaders::StockPass>> stockPasses; // none: the runtime never ran on the material
            std::vector<std::string> unsupported;
        };

        MaterialAudit ReadAudit(const MaterialRecord& material)
        {
            MaterialAudit audit{material.name, material.WawName(), material.t6Techset, std::nullopt, {}};
            const auto& runtime = material.shaderRuntime;
            if (!runtime.is_object() || !runtime.contains("stock_passes"))
                return audit;
            audit.stockPasses = runtime.at("stock_passes").get<std::vector<shaders::StockPass>>();
            audit.unsupported = runtime.value("unsupported", std::vector<std::string>());
            return audit;
        }

        Json Entry(const MaterialAudit& audit)
        {
            return Json{{"material", audit.material},
                        {"source", audit.source},
                        {"techset", audit.techset},
                        {"stock_passes", *audit.stockPasses},
                        {"unsupported", audit.unsupported}};
        }

        Json UnboundEntry(const MaterialAudit& audit)
        {
            return Json{{"material", audit.material}, {"source", audit.source}, {"techset", audit.techset}};
        }
    } // namespace

    StockShaderSummary WriteStockShaderReport(const std::vector<MaterialRecord>& materials, const fs::path& projectRoot)
    {
        StockShaderSummary summary;
        Json listed = Json::array(), unbound = Json::array();
        for (const auto& material : materials)
        {
            const auto audit = ReadAudit(material);
            if (!audit.stockPasses)
            {
                unbound.push_back(UnboundEntry(audit));
                ++summary.unbound;
                continue;
            }
            if (audit.stockPasses->empty())
                continue;
            listed.push_back(Entry(audit));
            ++summary.materials;
            summary.passes += static_cast<long long>(audit.stockPasses->size());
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
