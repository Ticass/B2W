#pragma once
// Which passes of a converted material still draw with BO2's own programs.
//
// A converted material starts from a stock T6 technique set (its donor); the
// shader runtime puts translated WaW programs (waw/runtime_*) into the slots
// it can bind. Every other pass the game can draw still runs a BO2 program,
// and so does a BO2 program only adapted to WaW data (waw/native_probe_*).
// The audit lists those passes so no stock shader is used without a report.

#include "core/text.h"
#include "shaders/techsets.h"

#include <string>
#include <string_view>
#include <vector>

namespace w2b::shaders
{
    struct StockPass
    {
        int slot = 0;
        std::string technique, vertexShader, pixelShader;
        bool stockVertex = false, stockPixel = false;
    };

    // the shader runtime report's form of a pass (its "stock_passes" entries)
    void to_json(util::Json& out, const StockPass& pass);
    void from_json(const util::Json& in, StockPass& pass);

    // a program the runtime translated from a WaW program
    bool IsTranslatedWawProgram(std::string_view name);
    // the drawn passes of `set` (debug slots aside) running a BO2 vertex or pixel program
    std::vector<StockPass> StockPasses(const T6TechniqueSet& set);
} // namespace w2b::shaders
