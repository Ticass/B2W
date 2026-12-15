#include "shaders/stock_passes.h"

#include <algorithm>
#include <optional>

namespace w2b::shaders
{
    namespace
    {
        // T6 MaterialTechniqueType: 0x1C (FAKELIGHT_NORMAL) on are tool and debug views
        constexpr int FIRST_DEBUG_SLOT = 0x1C;
        constexpr std::string_view TRANSLATED_PREFIX = "waw/runtime_";

        bool IsStock(const std::string& program)
        {
            return !program.empty() && !IsTranslatedWawProgram(program);
        }

        std::optional<StockPass> Audit(const int slot, const T6Technique& technique, const T6Pass& pass)
        {
            StockPass audited{slot, technique.name, pass.vertexShader, pass.pixelShader, IsStock(pass.vertexShader), IsStock(pass.pixelShader)};
            if (!audited.stockVertex && !audited.stockPixel)
                return std::nullopt;
            return audited;
        }
    } // namespace

    void to_json(util::Json& out, const StockPass& pass)
    {
        out = util::Json{{"slot", pass.slot},
                         {"technique", pass.technique},
                         {"vertex_shader", pass.vertexShader},
                         {"pixel_shader", pass.pixelShader},
                         {"stock_vertex", pass.stockVertex},
                         {"stock_pixel", pass.stockPixel}};
    }

    void from_json(const util::Json& in, StockPass& pass)
    {
        pass = StockPass{in.at("slot").get<int>(),
                         in.at("technique").get<std::string>(),
                         in.at("vertex_shader").get<std::string>(),
                         in.at("pixel_shader").get<std::string>(),
                         in.at("stock_vertex").get<bool>(),
                         in.at("stock_pixel").get<bool>()};
    }

    bool IsTranslatedWawProgram(const std::string_view name)
    {
        return name.starts_with(TRANSLATED_PREFIX);
    }

    std::vector<StockPass> StockPasses(const T6TechniqueSet& set)
    {
        std::vector<StockPass> found;
        const auto drawn = std::min<std::size_t>(set.techniques.size(), FIRST_DEBUG_SLOT);
        for (std::size_t slot = 0; slot < drawn; ++slot)
        {
            const auto& technique = set.techniques[slot].technique;
            if (!technique)
                continue;
            for (const auto& pass : technique->passes)
                if (auto audited = Audit(static_cast<int>(slot), *technique, pass))
                    found.push_back(std::move(*audited));
        }
        return found;
    }
} // namespace w2b::shaders
