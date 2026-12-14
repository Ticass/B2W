#pragma once
// The stock BO2 shader report of a build: every converted material pass that
// still draws with a BO2 program (see shaders/stock_passes.h), written to
// content_source/shaders/stock_passes.json and summed up in one warning.

#include "material_record.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace w2b::pipeline
{
    struct StockShaderSummary
    {
        long long materials = 0, passes = 0;
        long long unbound = 0; // materials the shader runtime never ran on: their whole donor is BO2's
    };

    StockShaderSummary WriteStockShaderReport(const std::vector<MaterialRecord>& materials, const std::filesystem::path& projectRoot);
    // BO2_STOCK_SHADER warning text, none when every pass runs translated WaW programs
    std::optional<std::string> StockShaderWarning(const StockShaderSummary& summary);
} // namespace w2b::pipeline
