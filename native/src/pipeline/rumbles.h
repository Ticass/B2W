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

    // A rumble a retained BO2 weapon plays by name, which T6 finds only once script registered it
    struct NativeWeaponRumble
    {
        std::string name;   // e.g. reload_small
        std::string weapon; // the definition under raw/weapons, e.g. mp/frag_grenade_zm
        std::string source; // the definition field, or the xanim whose note plays it
    };

    struct RumbleRegistration
    {
        std::vector<NativeWeaponRumble> rumbles; // precached by the level script
        std::set<std::string> registered;        // every name the level fills a rumble slot with
        std::set<std::string> Names() const;
        util::Json ToJson() const;
    };

    // t6zm.exe keeps registered rumble names in 47 config strings (sub_581C90 and sub_5F41C0 scan slots 1..47)
    constexpr std::size_t RUMBLE_SLOTS = 47;
    // the generated script the level script's main() calls first
    inline constexpr const char* RUMBLE_SCRIPT = "maps/mp/waw/_waw2bo2_rumbles.gsc";

    // The rumbles the retained BO2 weapons (weaponDefs, relative to raw/weapons) play through T6's
    // registered-name table, and every name the level registers (the map's precacheRumble calls, the
    // names weapon registration registers itself), counted against RUMBLE_SLOTS.
    RumbleRegistration NativeWeaponRumbles(const std::filesystem::path& project, const std::filesystem::path& raw,
                                           const std::vector<std::string>& weaponDefs);
    std::string RumbleRegistrationSource(const std::set<std::string>& names);

    // Renames the rumble notes (rmbnt#<name>) of every staged raw v17 xanim (project/xanim and
    // project/content_source/xanim) to plain notes, in place.
    // Throws std::invalid_argument when such an animation has no valid note section.
    std::vector<IgnoredRumbleNote> IgnoreRumbleNotes(const std::filesystem::path& project);

    // Throws StepError("ValueError") on a malformed rumble name or graph.
    // registeredNative: the rumbles NativeWeaponRumbles precaches, staged with the map's own
    RumbleStage StageRumbles(const std::filesystem::path& project, const std::vector<std::filesystem::path>& roots,
                             const std::filesystem::path& nativeRaw, const std::set<std::string>& registeredNative);
}
