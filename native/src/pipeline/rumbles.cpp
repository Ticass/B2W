#include "pipeline/rumbles.h"

#include "core/encoding.h"
#include "core/files.h"
#include "gsc/port/util.h"
#include "gsc/tokens.h"
#include "pipeline/finish.h"
#include "sound/bank.h"
#include "weapons/stage.h"

#include <array>
#include <cstring>
#include <map>
#include <set>

namespace w2b::pipeline
{
    namespace
    {
        namespace fs = std::filesystem;
        using Names = std::set<std::string, std::less<>>;
        using Paths = std::map<std::string, fs::path, std::less<>>;

        void AddWeaponProfiles(const fs::path& content, Names& names)
        {
            const auto runtime = content / "weapons.runtime.json";
            if (!fs::exists(runtime))
                return;
            const auto info = weapons::ReadAssetJson(runtime);
            for (const auto& name : info.at("weapons"))
            {
                const auto source = content / "weapons" / files::FromUtf8(name.get_ref<const std::string&>());
                if (!fs::is_regular_file(source))
                    continue;
                const auto fields = weapons::ReadInfo(source);
                for (const auto& [key, profile] : fields)
                {
                    if (!profile.empty() && gsc::Lower(key).ends_with("rumble"))
                        names.insert(profile);
                }
            }
        }

        void AddScriptProfiles(const fs::path& scripts, Names& names)
        {
            for (const auto& path : files::RGlob(scripts, ".gsc"))
            {
                const auto tokens = gsc::Tokenize(files::ReadText(path));
                for (std::size_t i = 0; i + 2 < tokens.size(); ++i)
                {
                    if (tokens[i + 1].text != "(" || tokens[i + 2].kind != gsc::Kind::String)
                        continue;
                    if (gsc::port::In(tokens[i].Low(), {"precacherumble", "playrumbleonentity", "playrumblelooponentity",
                                                        "playrumbleonposition"}))
                        names.insert(tokens[i + 2].text.substr(1, tokens[i + 2].text.size() - 2));
                }
            }
        }

        void AddGraphs(const fs::path& profile, const std::vector<fs::path>& roots, Paths& discovered, Names& missing)
        {
            std::string bytes;
            if (!files::ReadBytes(profile, bytes))
                throw std::runtime_error("cannot read " + files::Utf8(profile));
            const auto text = gsc::port::PyStrip(encoding::UniversalNewlines(encoding::Utf8Replace(bytes)));
            const auto fields = util::Split(text, "\\");
            if (fields.front() != "RUMBLE" || fields.size() % 2 != 1)
                throw std::invalid_argument("invalid rumble profile: " + files::Utf8(fs::path(profile).make_preferred()));
            auto search = roots;
            search.insert(search.begin(), profile.parent_path().parent_path());
            for (std::size_t i = 1; i < fields.size(); i += 2)
            {
                const auto name = fields[i + 1];
                if (name.empty() || !gsc::port::In(fields[i], {"lowRumbleFile", "highRumbleFile"}))
                    continue;
                weapons::OutputName("rumble graph", std::string(name));
                const auto relative = fs::path("rumble") / files::FromUtf8(name);
                const auto source = weapons::FindSource(search, relative);
                const auto key = weapons::PosixPath(relative);
                if (source.empty())
                    missing.insert(key);
                else
                    discovered[key] = source;
            }
        }

        // T6 (t6zm.exe Plutonium): the client notetrack handler sub_79E960 ends with
        // `if (!strncmp(note, "rmbnt#", 6)) sub_4DCCA0(..., note + 6, ...)`, which plays the rumble through
        // sub_7BA580; an unregistered name there raises sub_6013A0(1, "Could not play rumble asset '%s' because
        // it was not registered and loaded.") and drops the client. T4 (t4sp.exe): the handler sub_442320 tests
        // only anim_gunhand, footstep_, dogstep_, sound_, end and sndnt#, and t4sp.exe has no rmbnt string at
        // all: in WaW the note played nothing.
        constexpr std::string_view RUMBLE_NOTE = "rmbnt#";
        constexpr char PLAIN_SEPARATOR = '_'; // same length: offsets and frames stay as staged

        struct Note
        {
            std::size_t offset; // of the name in the raw animation
            std::string name;
            uint16_t frame;
        };

        // the note section of a raw v17 xanim: count byte, then name\0 frame(u16) per note, to the end
        std::vector<Note> ReadNotes(const std::string& raw)
        {
            uint16_t version = 0;
            if (raw.size() >= 2)
                std::memcpy(&version, raw.data(), 2);
            if (raw.size() < 7 || version != 17)
                throw std::invalid_argument("rumble notes require a raw v17 animation");
            // NotificationOffsetOf reads without bounds: past the data is no valid section
            const auto start = sound::NotificationOffsetOf(raw + std::string(1 << 16, '\0'));
            if (start >= raw.size())
                throw std::invalid_argument("raw animation has no valid notification suffix");
            std::vector<Note> notes;
            std::size_t pos = start + 1;
            for (int n = 0; n < static_cast<unsigned char>(raw[start]); ++n)
            {
                const auto end = raw.find('\0', pos);
                if (end == std::string::npos || end + 3 > raw.size())
                    throw std::invalid_argument("raw animation has no valid notification suffix");
                uint16_t frame = 0;
                std::memcpy(&frame, raw.data() + end + 1, 2);
                notes.push_back({pos, raw.substr(pos, end - pos), frame});
                pos = end + 3;
            }
            if (pos != raw.size())
                throw std::invalid_argument("raw animation has no valid notification suffix");
            return notes;
        }

        void IgnoreAnimationRumbleNotes(const fs::path& path, const std::string& animation, std::vector<IgnoredRumbleNote>& ignored)
        {
            std::string raw;
            if (!files::ReadBytes(path, raw))
                throw std::runtime_error("cannot read " + files::Utf8(path));
            if (raw.find(RUMBLE_NOTE) == std::string::npos)
                return;
            std::vector<Note> notes;
            try
            {
                notes = ReadNotes(raw);
            }
            catch (const std::invalid_argument& e)
            {
                throw std::invalid_argument(std::string(e.what()) + ": " + animation);
            }
            const std::size_t before = ignored.size();
            for (const auto& note : notes)
            {
                if (!note.name.starts_with(RUMBLE_NOTE))
                    continue;
                raw[note.offset + RUMBLE_NOTE.size() - 1] = PLAIN_SEPARATOR;
                ignored.push_back({animation, note.name, raw.substr(note.offset, note.name.size()), note.frame});
            }
            if (ignored.size() != before)
                files::WriteBytes(path, raw);
        }
    }

    namespace
    {
        // T6 weapon registration (t6zm.exe 0x548D1D, 0x548D35, 0x548D4D) passes these three WeaponDef
        // strings (+0x900, +0x908, +0x904; OAT's T6 WeaponDef order) to the rumble registrar sub_581C90
        // itself. explosionRumble is not among them.
        constexpr std::array<std::string_view, 3> SELF_REGISTERED_FIELDS{"fireRumble", "meleeImpactRumble", "reloadRumble"};
        constexpr std::string_view EXPLOSION_FIELD = "explosionRumble";

        // the note names after rmbnt# in an animation; a note name is a NUL-terminated string
        std::set<std::string> AnimationRumbleNotes(const fs::path& path)
        {
            std::string raw;
            if (!files::ReadBytes(path, raw))
                throw std::runtime_error("cannot read " + files::Utf8(path));
            std::set<std::string> names;
            for (auto at = raw.find(RUMBLE_NOTE); at != std::string::npos; at = raw.find(RUMBLE_NOTE, at + 1))
            {
                const auto start = at + RUMBLE_NOTE.size();
                const auto end = raw.find('\0', start);
                if (end == std::string::npos || end == start)
                    throw std::invalid_argument("unterminated rumble note in " + files::Utf8(fs::path(path).make_preferred()));
                names.insert(raw.substr(start, end - start));
            }
            return names;
        }

        void AddSelfRegistered(const weapons::InfoFields& fields, std::set<std::string>& registered)
        {
            for (const auto key : SELF_REGISTERED_FIELDS)
                if (const auto& name = weapons::Field(fields, key); !name.empty())
                    registered.insert(name);
        }

        // the zone's path, else the same name in another weapons folder: zm_test.zone lists
        // mp/zombie_bowie_flourish, whose definition the mod tools keep under raw/weapons/sp
        fs::path WeaponDefinition(const fs::path& raw, const std::string& weapon)
        {
            const auto listed = raw / "weapons" / files::FromUtf8(weapon);
            if (fs::is_regular_file(listed))
                return listed;
            for (const auto* folder : {"", "mp", "sp"})
                if (const auto candidate = raw / "weapons" / folder / listed.filename(); fs::is_regular_file(candidate))
                    return candidate;
            return {};
        }

        void AddNativeWeapon(const fs::path& raw, const std::string& weapon, RumbleRegistration& result)
        {
            const auto definition = WeaponDefinition(raw, weapon);
            if (definition.empty())
                throw std::invalid_argument("retained BO2 weapon has no raw definition: " + files::Utf8((raw / "weapons" / files::FromUtf8(weapon)).make_preferred()));
            const auto fields = weapons::ReadInfo(definition);
            AddSelfRegistered(fields, result.registered);
            if (const auto& name = weapons::Field(fields, EXPLOSION_FIELD); !name.empty())
                result.rumbles.push_back({name, weapon, std::string(EXPLOSION_FIELD)});
            Names animations;
            for (const auto& [key, value] : fields)
                if (!value.empty() && gsc::Lower(key).find("anim") != std::string::npos)
                    animations.insert(value);
            for (const auto& animation : animations)
            {
                const auto path = raw / "xanim" / files::FromUtf8(animation);
                if (!fs::is_regular_file(path))
                    continue;
                for (const auto& name : AnimationRumbleNotes(path))
                    result.rumbles.push_back({name, weapon, "xanim " + animation});
            }
        }

        void AddConvertedWeapons(const fs::path& content, std::set<std::string>& registered)
        {
            const auto runtime = content / "weapons.runtime.json";
            if (!fs::exists(runtime))
                return;
            const auto info = weapons::ReadAssetJson(runtime);
            for (const auto& name : info.at("weapons"))
            {
                const auto source = content / "weapons" / files::FromUtf8(name.get_ref<const std::string&>());
                if (fs::is_regular_file(source))
                    AddSelfRegistered(weapons::ReadInfo(source), registered);
            }
        }

        void AddScriptPrecaches(const fs::path& scripts, std::set<std::string>& registered)
        {
            for (const auto& path : files::RGlob(scripts, ".gsc"))
            {
                const auto tokens = gsc::Tokenize(files::ReadText(path));
                for (std::size_t i = 0; i + 2 < tokens.size(); ++i)
                    if (tokens[i].Low() == "precacherumble" && tokens[i + 1].text == "(" && tokens[i + 2].kind == gsc::Kind::String)
                        registered.insert(tokens[i + 2].text.substr(1, tokens[i + 2].text.size() - 2));
            }
        }
    }

    std::set<std::string> RumbleRegistration::Names() const
    {
        std::set<std::string> names;
        for (const auto& rumble : rumbles)
            names.insert(rumble.name);
        return names;
    }

    util::Json RumbleRegistration::ToJson() const
    {
        util::Json list = util::Json::array();
        for (const auto& r : rumbles)
            list.push_back({{"name", r.name}, {"weapon", r.weapon}, {"source", r.source}});
        return {{"precached", list}, {"registered", registered}, {"slots", RUMBLE_SLOTS}};
    }

    RumbleRegistration NativeWeaponRumbles(const fs::path& project, const fs::path& raw, const std::vector<std::string>& weaponDefs)
    try
    {
        RumbleRegistration result;
        for (const auto& weapon : weaponDefs)
            AddNativeWeapon(raw, weapon, result);
        AddConvertedWeapons(project / "content_source", result.registered);
        AddScriptPrecaches(project / "maps/mp/waw", result.registered);
        for (const auto& rumble : result.rumbles)
            result.registered.insert(rumble.name);
        return result;
    }
    catch (const std::invalid_argument& error)
    {
        throw StepError("ValueError", error.what());
    }
    catch (const weapons::WeaponError& error)
    {
        throw StepError("ValueError", error.what());
    }

    std::string RumbleRegistrationSource(const std::set<std::string>& names)
    {
        // T6 plays a rumble only by a name precacheRumble (t6zm.exe 0x84EFA0 -> sub_581C90) put in its
        // table: the player rumble sub_7BA580 looks it up with sub_5F41C0 and drops the client on a miss
        // (0x7BA5D4). Stock BO2 registers its weapons' rumbles in maps\mp\zombies\_load::main, which the
        // whole-map port does not run (the map's own _load runs), so the level registers them here, before
        // any wait as precacheRumble requires.
        std::string text = "// waw2bo2: rumbles the retained BO2 weapons play by name, registered before any wait (generated).\n\ninit()\n{\n";
        for (const auto& name : names)
            text += "    precacherumble( \"" + name + "\" );\n";
        return text + "}\n";
    }

    std::vector<IgnoredRumbleNote> IgnoreRumbleNotes(const fs::path& project)
    {
        std::vector<IgnoredRumbleNote> ignored;
        // the map zone's animations, and the weapons' (content_source, linked into mod.ff)
        for (const auto* tree : {"xanim", "content_source/xanim"})
        {
            const auto root = project / tree;
            std::error_code error;
            if (!fs::is_directory(root, error))
                continue;
            for (const auto& path : files::GlobSuffix(root, ""))
            {
                if (fs::is_regular_file(path, error))
                    IgnoreAnimationRumbleNotes(path, weapons::PosixPath(path.lexically_relative(project)), ignored);
            }
        }
        return ignored;
    }

    util::Json RumbleStage::ToJson() const
    {
        util::Json notes = util::Json::array();
        for (const auto& n : ignoredNotes)
            notes.push_back({{"animation", n.animation}, {"note", n.note}, {"renamed", n.renamed}, {"frame", n.frame}});
        return {{"files", files}, {"missing", missing}, {"native_profiles", nativeProfiles}, {"ignored_notes", notes}};
    }

    RumbleStage StageRumbles(const fs::path& project, const std::vector<fs::path>& roots, const fs::path& nativeRaw,
                             const std::set<std::string>& registeredNative)
    try
    {
        Names profiles, native, missing;
        AddWeaponProfiles(project / "content_source", profiles);
        AddScriptProfiles(project / "maps/mp/waw", profiles);
        profiles.insert(registeredNative.begin(), registeredNative.end());
        Paths discovered;
        for (const auto& name : profiles)
        {
            weapons::OutputName("rumble", name);
            const auto relative = fs::path("rumble") / files::FromUtf8(name);
            const auto key = weapons::PosixPath(relative);
            auto source = weapons::FindSource(roots, relative);
            if (source.empty() && !nativeRaw.empty() && fs::is_regular_file(nativeRaw / relative))
            {
                source = nativeRaw / relative;
                native.insert(name);
            }
            if (source.empty())
            {
                missing.insert(key);
                continue;
            }
            discovered[key] = source;
            AddGraphs(source, roots, discovered, missing);
        }
        std::vector<std::string> staged;
        for (const auto& [name, source] : discovered)
        {
            const auto target = project / files::FromUtf8(name);
            std::error_code error;
            if (!fs::equivalent(source, target, error))
                weapons::CopySource(source, target);
            staged.push_back(name);
        }
        return {std::move(staged), {missing.begin(), missing.end()}, {native.begin(), native.end()}, IgnoreRumbleNotes(project)};
    }
    catch (const std::invalid_argument& error)
    {
        throw StepError("ValueError", error.what());
    }
    catch (const weapons::WeaponError& error)
    {
        throw StepError("ValueError", error.what());
    }
}
