#pragma once
// T6 resolves every %animation of a script against its #using_animtree tree when the
// server or client scripts load, and refuses the whole load on the first one missing
// ("Server script compile error: animation '<name>' not defined in anim tree '<tree>'").
// The BO2 compiler does not check it, so the staged scripts are checked here, all at once.

#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace w2b::pipeline
{
    // Every name an .atr declares (animations and the groups that hold them) and the root every tree has.
    std::set<std::string, std::less<>> TreeNames(std::string_view atr);

    // Staged .gsc/.csc under project, one line per reference T6 would refuse:
    // "<script>:<line>: animation '<name>' not defined in anim tree '<tree>'".
    // A tree is the project's animtrees/<tree>.atr, else bo2Raw/animtrees/<tree>.atr.
    std::vector<std::string> CheckAnimationTrees(const std::filesystem::path& project, const std::filesystem::path& bo2Raw);
}
