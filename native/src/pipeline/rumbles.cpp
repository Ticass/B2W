#include "pipeline/rumbles.h"

#include "core/encoding.h"
#include "core/files.h"
#include "gsc/port/util.h"
#include "gsc/tokens.h"
#include "pipeline/finish.h"
#include "sound/bank.h"
#include "weapons/stage.h"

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

    RumbleStage StageRumbles(const fs::path& project, const std::vector<fs::path>& roots, const fs::path& nativeRaw)
    try
    {
        Names profiles, native, missing;
        AddWeaponProfiles(project / "content_source", profiles);
        AddScriptProfiles(project / "maps/mp/waw", profiles);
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
