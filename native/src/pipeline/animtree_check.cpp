#include "pipeline/animtree_check.h"

#include "core/files.h"
#include "core/regex.h"
#include "gsc/port/rewrites.h"
#include "gsc/tokens.h"

#include <algorithm>
#include <map>
#include <optional>

namespace w2b::pipeline
{
    namespace
    {
        namespace fs = std::filesystem;
        using Names = std::set<std::string, std::less<>>;

        bool IsNameChar(const char c)
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        }

        class Trees
        {
          public:
            Trees(fs::path project, fs::path bo2Raw) : project_(std::move(project)), bo2Raw_(std::move(bo2Raw)) {}

            // nullptr: neither the project nor BO2 has the tree
            const Names* Find(const std::string& tree)
            {
                if (const auto it = cache_.find(tree); it != cache_.end())
                    return it->second ? &*it->second : nullptr;
                std::optional<Names> names;
                for (const auto& root : {project_, bo2Raw_})
                {
                    const auto path = root / "animtrees" / files::FromUtf8(tree + ".atr");
                    std::error_code error;
                    if (!root.empty() && fs::is_regular_file(path, error))
                    {
                        names = TreeNames(files::ReadText(path));
                        break;
                    }
                }
                const auto& stored = cache_[tree] = std::move(names);
                return stored ? &*stored : nullptr;
            }

          private:
            fs::path project_, bo2Raw_;
            std::map<std::string, std::optional<Names>> cache_;
        };

        void CheckScript(const fs::path& path, const std::string& script, Trees& trees, std::vector<std::string>& problems)
        {
            static const regex::Regex usingTree(R"re(#using_animtree\s*\(\s*"([^"]+)"\s*\))re", regex::IGNORECASE);
            const auto tokens = gsc::Tokenize(files::ReadText(path));
            std::optional<std::string> tree;
            for (long long i = 0; i < static_cast<long long>(tokens.size()); ++i)
            {
                const auto& token = tokens[static_cast<std::size_t>(i)];
                if (token.kind == gsc::Kind::Directive)
                {
                    if (const auto m = usingTree.MatchAt(token.text))
                        tree = gsc::Lower((*m)[1]);
                    continue;
                }
                if (!gsc::port::IsAnimationRef(tokens, i))
                    continue;
                const auto name = tokens[static_cast<std::size_t>(i + 1)].Low();
                const auto where = script + ":" + std::to_string(token.line) + ": animation '" + name + "'";
                if (!tree)
                    problems.push_back(where + " used with no #using_animtree");
                else if (const auto* names = trees.Find(*tree); !names)
                    problems.push_back(where + ": anim tree '" + *tree + "' is in neither the map nor BO2");
                else if (!names->contains(name))
                    problems.push_back(where + " not defined in anim tree '" + *tree + "'");
            }
        }
    }

    Names TreeNames(const std::string_view atr)
    {
        Names names{gsc::port::ANIMTREE_ROOT};
        std::size_t i = 0;
        while (i < atr.size())
        {
            if (atr.compare(i, 2, "//") == 0)
            {
                i = atr.find('\n', i);
                if (i == std::string_view::npos)
                    break;
                continue;
            }
            if (!IsNameChar(atr[i]))
            {
                ++i;
                continue;
            }
            const auto start = i;
            while (i < atr.size() && IsNameChar(atr[i]))
                ++i;
            names.insert(gsc::Lower(atr.substr(start, i - start)));
        }
        return names;
    }

    std::vector<std::string> CheckAnimationTrees(const fs::path& project, const fs::path& bo2Raw)
    {
        Trees trees(project, bo2Raw);
        std::vector<std::string> problems;
        for (const auto* suffix : {".gsc", ".csc"})
            for (const auto& path : files::RGlob(project, suffix))
            {
                auto script = files::Utf8(path.lexically_relative(project));
                std::ranges::replace(script, '\\', '/');
                CheckScript(path, script, trees, problems);
            }
        return problems;
    }
}
