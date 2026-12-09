#pragma once

#include "core/text.h"

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace w2b::pipeline
{
    // A staged animation note T6 would play as a rumble and T4 played as nothing
    struct IgnoredRumbleNote
    {
        std::string animation; // path relative to the project, e.g. content_source/xanim/waw_xanim/<name>
        std::string note;      // the source note, e.g. rmbnt#reload_clipin
        std::string renamed;   // the plain note staged in its place
        uint16_t frame = 0;
    };

    struct RumbleStage
    {
        std::vector<std::string> files;        // staged rumble/ paths
        std::set<std::string> missing;         // referenced, found in no root
        std::set<std::string> nativeProfiles;  // taken from BO2's raw/
        std::vector<IgnoredRumbleNote> ignoredNotes;
        util::Json ToJson() const;
    };

    // Renames the rumble notes (rmbnt#<name>) of every staged raw v17 xanim (project/xanim and
    // project/content_source/xanim) to plain notes, in place.
    // Throws std::invalid_argument when such an animation has no valid note section.
    std::vector<IgnoredRumbleNote> IgnoreRumbleNotes(const std::filesystem::path& project);

    // Throws StepError("ValueError") on a malformed rumble name or graph.
    RumbleStage StageRumbles(const std::filesystem::path& project, const std::vector<std::filesystem::path>& roots,
                             const std::filesystem::path& nativeRaw);
}
