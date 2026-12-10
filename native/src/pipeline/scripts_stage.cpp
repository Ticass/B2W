// t6bridge.port_scripts: the WaW map's gameplay and client scripts, their
// animation dependencies, script models and HUD materials (see scripts_stage.h).
#include "scripts_stage.h"

#include "assets/resolver.h"
#include "barriers/barriers.h"
#include "core/asset_paths.h"
#include "core/regex.h"
#include "extract/cache.h"
#include "extract/stockwaw.h"
#include "extract/wawsource.h"
#include "bridge_assets.h"
#include "gsc/port/api.h"
#include "gsc/port/clientport.h"
#include "gsc/port/generators.h"
#include "gsc/port/portmap.h"
#include "gsc/port/rewrites.h"
#include "gsc/port/support.h"
#include "gsc/port/zombiebehavior.h"
#include "gsc/tokens.h"
#include "modutil.h"
#include "weapons/weapon.h"

#include <algorithm>
#include <map>
#include <set>

namespace w2b::pipeline
{
    using mod::Bytes;
    using mod::Copy;
    using mod::Generic;
    using mod::IsDir;
    using mod::IsFile;
    using mod::Lower;
    using mod::StartsWith;
    using mod::Str;
    using util::Json;
    namespace port = gsc::port;

    namespace
    {
        const std::string CORE_ANIMTREE_HEADER = "// waw2bo2: WaW animtree";
        const std::vector<std::string> AMBIENT_AND_MUSIC_CALLS{"declareambientpackage", "addambientelement", "declareambientroom", "setambientroomreverb",
                                                               "setambientroomtone", "activateambientpackage", "activateambientroom", "declaremusicstate",
                                                               "musicalias", "musicaliasloop", "musicwaittilldone", "musicwaittillstingerdone", "musicstinger"};
        const std::vector<std::string> REPLACE_CHUNK_SCRIPTS{"maps\\_zombiemode_blockers_new", "maps\\_zombiemode_blockers"};
        const std::map<std::string, std::string> ENGINE_BUILTIN_MATERIALS{{"setelectrified", "zombie_electric_shock_overlay"}};

        Json ReadJson(const fs::path& p)
        {
            return mod::Json(p);
        }

        std::vector<fs::path> Paths(const Json& values)
        {
            std::vector<fs::path> out;
            for (const auto& v : values)
                out.push_back(files::FromUtf8(v.get<std::string>()));
            return out;
        }

        int ZoneRank(const std::string& zone)
        {
            return StartsWith(zone, "nazi_zombie") ? 0 : StartsWith(zone, "localized") ? 2 : 1;
        }

        // assetresolve.Resolver: find and roots (source roots, then the stock dumps used)
        class Resolver
        {
        public:
            Resolver(std::vector<fs::path> roots, extract::StockWaw* stock) : sourceRoots(std::move(roots)), stock_(stock)
            {
            }

            std::optional<fs::path> Find(const std::string& kind, const std::string& name)
            {
                const auto relative = assets::SourcePath({kind, name});
                const bool loaded = kind == "loadedsound";
                for (const auto& root : sourceRoots)
                    if (auto p = assets::FindFile(root, relative, loaded); !p.empty())
                        return p;
                if (StartsWith(kind, "accuracy_"))
                {
                    for (const auto& [_, root] : stockRoots)
                        if (IsFile(root / relative))
                            return root / relative;
                    return std::nullopt;
                }
                if (!stock_)
                    return std::nullopt;
                const auto hit = stock_->RootFor(kind, name);
                if (!hit)
                    return std::nullopt;
                stockRoots[hit->first] = hit->second;
                if (auto p = assets::FindFile(hit->second, relative, loaded); !p.empty())
                    return p;
                return std::nullopt;
            }

            std::vector<fs::path> Roots() const
            {
                auto out = sourceRoots;
                std::vector<std::string> zones;
                for (const auto& [z, _] : stockRoots)
                    zones.push_back(z);
                std::sort(zones.begin(), zones.end(), [](const std::string& a, const std::string& b) { return std::pair(ZoneRank(a), a) < std::pair(ZoneRank(b), b); });
                for (const auto& z : zones)
                    out.push_back(stockRoots.at(z));
                return out;
            }

            std::vector<fs::path> sourceRoots;
            std::map<std::string, fs::path> stockRoots;

        private:
            extract::StockWaw* stock_;
        };

        // T4's actor melee (t4sp.exe sub_54FF60) deals the actor weapon's meleeDamage. A WaW
        // zombie aitype names no weapon, so the actor holds defaultweapon, which WaW loads
        // from its common zone.
        std::optional<int> DefaultWeaponMeleeDamage(const std::vector<fs::path>& roots, extract::StockWaw* stock, extract::WawSource* source,
                                                    std::vector<std::string>& warnings)
        {
            const std::string name = "defaultweapon";
            Resolver resolver(roots, stock);
            auto file = resolver.Find("weapon", name);
            if (!file && source)
                if (const auto compiled = source->Compile("weapon", name))
                {
                    file = Resolver({*compiled}, nullptr).Find("weapon", name);
                    if (file)
                        warnings.push_back("WAW_SOURCE_ASSET weapon " + name + ": in no compiled WaW zone; read from WaW Mod Tools");
                }
            if (!file)
            {
                warnings.push_back("WAW_ASSET_ABSENT weapon " + name + ": zombie melee keeps T6's ai_meleeDamage");
                return std::nullopt;
            }
            return static_cast<int>(weapons::NumericField(weapons::ReadInfo(*file), "meleeDamage"));
        }

        // list(dict.fromkeys(paths))
        std::vector<fs::path> Dedupe(const std::vector<fs::path>& paths)
        {
            std::vector<fs::path> out;
            std::set<std::string> seen;
            for (const auto& p : paths)
                if (seen.insert(Str(p)).second)
                    out.push_back(p);
            return out;
        }

        std::vector<std::string> FindAllGroup(const regex::Regex& regex, const std::string& text)
        {
            std::vector<std::string> out;
            for (const auto& m : regex.FindAll(text))
                out.push_back(m[0]);
            return out;
        }

        // byte offset of a code point offset in UTF-8 text
        size_t ByteOffset(const std::string& text, const long long codePoint)
        {
            long long count = 0;
            for (size_t i = 0; i < text.size(); i++)
                if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
                {
                    if (count == codePoint)
                        return i;
                    count++;
                }
            return text.size();
        }

        // wrapped_literals: assets named through a helper that hands its parameter to an asset call
        // (callNames, e.g. "precachemodel|setmodel"): the string literals its callers pass there,
        // whatever the other arguments are (harrybo21's add_perk( "specialty_armorvest", 2500, ..., "vending_juggernaut_shader", ... ))
        std::set<std::string> WrappedLiterals(const std::vector<std::string>& texts, const std::string& callNames)
        {
            static const regex::Regex function("^([A-Za-z_]\\w*)\\s*\\(([^)]*)\\)\\s*\\{", regex::MULTILINE);
            std::map<std::string, std::set<size_t>> wrappers;
            for (const auto& text : texts)
                for (const auto& m : function.FindIter(text))
                {
                    const auto start = ByteOffset(text, m.End(0));
                    int depth = 0;
                    size_t end = text.size();
                    for (size_t i = start - 1; i < text.size(); i++)
                    {
                        depth += text[i] == '{' ? 1 : text[i] == '}' ? -1 : 0;
                        if (depth == 0)
                        {
                            end = i;
                            break;
                        }
                    }
                    const auto body = text.substr(start, end - start);
                    size_t index = 0;
                    const auto params = m[2];
                    for (const auto part : util::Split(params, ","))
                    {
                        const auto param = std::string(util::Strip(part));
                        if (!param.empty() &&
                            regex::Regex("\\b(?:waw_)?(?:" + callNames + ")\\s*\\(\\s*" + regex::Escape(param) + "\\s*[,)]", regex::IGNORECASE).Search(body))
                            wrappers[Lower(m[1])].insert(index);
                        index++;
                    }
                }
            std::set<std::string> found;
            if (wrappers.empty())
                return found;
            for (const auto& text : texts)
            {
                std::vector<gsc::Token> toks;
                try
                {
                    toks = gsc::Tokenize(text);
                }
                catch (const gsc::GscSyntaxError&)
                {
                    continue;
                }
                for (size_t i = 0; i + 1 < toks.size(); i++)
                {
                    if (toks[i].kind != gsc::Kind::Ident || toks[i + 1].text != "(")
                        continue;
                    const auto wrapper = wrappers.find(toks[i].Low());
                    if (wrapper == wrappers.end())
                        continue;
                    // the call's arguments, split at depth 0
                    std::vector<std::vector<const gsc::Token*>> args(1);
                    int depth = 0;
                    for (size_t j = i + 2; j < toks.size(); j++)
                    {
                        const auto& t = toks[j];
                        if (t.kind == gsc::Kind::Punct && (t.text == "(" || t.text == "[" || t.text == "{"))
                            depth++;
                        else if (t.kind == gsc::Kind::Punct && (t.text == ")" || t.text == "]" || t.text == "}"))
                        {
                            if (depth-- == 0)
                                break;
                        }
                        else if (depth == 0 && t.kind == gsc::Kind::Punct && t.text == ",")
                        {
                            args.emplace_back();
                            continue;
                        }
                        args.back().push_back(&t);
                    }
                    for (const auto index : wrapper->second)
                        if (index < args.size() && args[index].size() == 1 && args[index][0]->kind == gsc::Kind::String)
                        {
                            const auto& literal = args[index][0]->text;
                            if (literal.size() > 2)
                                found.insert(literal.substr(1, literal.size() - 2));
                        }
                }
            }
            return found;
        }

        std::set<std::string> WrappedModelLiterals(const std::vector<std::string>& texts)
        {
            return WrappedLiterals(texts, "precachemodel|setmodel|setviewmodel|attach");
        }

        std::string SourceText(const port::Sources& sources, const std::string& key)
        {
            const auto* text = sources.Source(key);
            return text ? *text : std::string();
        }
    } // namespace

    ScriptPort PortScripts(const ScriptPortRequest& request)
    {
        const auto& stage = request.stage;
        const auto& projectRoot = request.projectRoot;
        const auto& mapScript = request.mapScript;
        const auto& bo2Root = request.bo2Root;
        auto modelRoots = request.modelRoots;
        const bool stockPerks = request.stockPerks, stockMap = request.stockMap;
        auto* stock = request.stock;
        auto* modToolsSource = request.source;
        const auto mapName = files::Utf8(mapScript.stem());
        std::vector<std::string> warnings, errors;
        Json scripts = Json::object();
        const auto finish = [&](const std::set<std::string>& models)
        {
            return ScriptPort{std::move(scripts), warnings, errors,
                              {models.begin(), models.end()}, std::move(modelRoots)};
        };
        // the map zone's own rawfiles first; nullopt marks the map zone's place
        std::vector<fs::path> scriptRoots;
        if (std::ranges::all_of(request.roots, [](const auto& root) { return root.has_value(); }))
            scriptRoots.push_back(mapScript.parent_path().parent_path());
        for (const auto& r : request.roots)
            scriptRoots.push_back(r ? *r : mapScript.parent_path().parent_path());
        std::vector<fs::path> iwds;
        {
            std::set<std::string> seen;
            for (const auto& d : request.iwdDirs)
            {
                std::error_code e;
                if (!IsDir(d))
                    continue;
                for (const auto& entry : fs::directory_iterator(d, e))
                    if (Lower(files::Utf8(entry.path().extension())) == ".iwd" && seen.insert(Str(entry.path())).second)
                        iwds.push_back(entry.path());
            }
            std::sort(iwds.begin(), iwds.end(), [](const fs::path& a, const fs::path& b) { return Lower(Str(a)) < Lower(Str(b)); });
        }
        const auto& stockScripts = request.stockScripts;
        std::error_code e;
        if (!stockScripts || !fs::exists(*stockScripts, e))
        {
            errors.push_back("no stock WaW scripts (--waw-stock-scripts): cannot tell the map's scripts from the WaW framework");
            return finish({});
        }
        port::SetCompatDir(extract::ResourceRoot() / "src/waw2bo2/compat");
        const auto api = port::T6Api::Load(extract::ResourceRoot() / "src/waw2bo2/compat/t6_script_api.json", stage / "t6api_cache.json");
        port::Sources sources(scriptRoots, iwds, stockScripts, request.stockVariantRoots);
        sources.BindZombieFramework("maps/" + mapName);
        const auto& definition = port::Api()["zombie_runtime"];
        const auto actorTypes = port::zombieappearance::SourceActorTypes(projectRoot);
        std::optional<port::ActorTemplates> actorTemplate;
        if (!actorTypes.empty())
        {
            port::ActorTemplates templates;
            for (const auto& [kind, cfg] : definition["actor_templates"].items())
            {
                const auto name = cfg.is_string() ? cfg.get<std::string>() : cfg["aitype"].get<std::string>();
                templates[kind] = files::ReadText(bo2Root / "raw/aitype" / files::FromUtf8(name + ".gsc"));
            }
            actorTemplate = templates;
        }
        // trees staged by an earlier run
        if (IsDir(projectRoot / "animtrees"))
            for (const auto& entry : fs::directory_iterator(projectRoot / "animtrees", e))
                if (Lower(files::Utf8(entry.path().extension())) == ".atr" && StartsWith(mod::ReadReplace(entry.path()), CORE_ANIMTREE_HEADER))
                    fs::remove(entry.path(), e);
        std::set<std::string> animtrees;
        for (const auto& dir : {bo2Root / "raw" / "animtrees", projectRoot / "animtrees"})
            if (IsDir(dir))
                for (const auto& entry : fs::directory_iterator(dir, e))
                    if (Lower(files::Utf8(entry.path().extension())) == ".atr")
                        animtrees.insert(files::Utf8(entry.path().stem()));
        // stage_core_animtrees: original animations reached by the script resolver
        std::map<std::string, std::set<std::string>> coreTrees;
        std::vector<std::string> xanims;
        {
            // whole-map: the trees of every script the port reaches (animscripts, _anim, the map's player tree)
            auto requirements = port::DiscoverAnimationDependencies(sources, api, mapName, actorTypes, true);
            const auto [movementTree, movement] = port::zombiebehavior::MovementSetsOf(sources, definition, mapName);
            if (movementTree && !movement.empty())
            {
                auto& names = requirements[*movementTree];
                for (const auto& [_, clips] : movement)
                    names.insert(clips.begin(), clips.end());
                for (const auto& [_, clips] : port::zombiebehavior::MeleeSets(sources, definition, mapName))
                    names.insert(clips.begin(), clips.end());
            }
            Resolver resolver(modelRoots, stock);
            for (const auto& [tree, wanted] : requirements)
            {
                std::vector<std::string> found;
                for (const auto& name : wanted)
                {
                    if (name == port::ANIMTREE_ROOT)
                        continue;
                    const auto src = resolver.Find("xanim", name);
                    if (!src)
                    {
                        warnings.push_back("UNSUPPORTED_XANIM " + name + " (animtree " + tree + "): no WaW xanim in any zone dump; references become undefined");
                        continue;
                    }
                    const auto target = port::AnimationAssetName(name);
                    const auto dst = projectRoot / "xanim" / files::FromUtf8(target);
                    fs::create_directories(dst.parent_path());
                    Copy(*src, dst);
                    found.push_back(name);
                    xanims.push_back(target);
                }
                if (found.empty())
                    continue;
                const auto atr = projectRoot / "animtrees" / files::FromUtf8(port::AnimationTreeName(tree) + ".atr");
                fs::create_directories(atr.parent_path());
                std::string text = CORE_ANIMTREE_HEADER + " " + tree + ", animations with WaW xanims\n";
                for (const auto& n : found)
                    text += port::AnimationAssetName(n) + "\n";
                files::WriteText(atr, text);
                coreTrees[tree] = std::set<std::string>(found.begin(), found.end());
            }
            modelRoots = Dedupe(resolver.Roots());
        }
        // the map's own client scripts (stale ports of an earlier run removed first)
        const auto clientDir = projectRoot / "clientscripts/mp/waw";
        for (const auto& old : files::RGlob(clientDir, ".csc"))
            if (StartsWith(mod::ReadReplace(old), port::clientport::PORT_HEADER))
                fs::remove(old, e);
        std::set<std::string> builtins;
        for (const auto& [k, _] : api.builtins)
            builtins.insert(k);
        for (const auto& [k, _] : api.methods)
            builtins.insert(k);
        // WaW's sound runtime calls stay on T6's audio scripts (the sound rules); WaW's Tesla
        // client library is ported with the rest of the map's client scripts.
        auto staged = port::clientport::StagedClientModules(mapName, files::Utf8(projectRoot.filename()));
        staged.erase("clientscripts\\_zombiemode_tesla");
        const auto client = port::clientport::PortMapClient(sources, mapName, projectRoot, staged, builtins,
                                                            {{"clientscripts\\" + Lower(mapName) + "_amb", std::set<std::string>(AMBIENT_AND_MUSIC_CALLS.begin(), AMBIENT_AND_MUSIC_CALLS.end())}},
                                                            &api);
        port::PortMapOptions options;
        options.animtrees = animtrees;
        options.coreAnimtrees = coreTrees;
        options.bo2StockPerks = stockPerks;
        options.actorTypes = actorTypes;
        options.actorTemplate = actorTemplate;
        options.stockMap = stockMap;
        options.clientPorted = mod::Truthy(Json{{"c", client}}, "c");
        options.wholeMap = true;
        // port_map rebuilds its source view from the arguments the sources were made with
        port::Sources fresh(scriptRoots, iwds, stockScripts, request.stockVariantRoots);
        fresh.BindZombieFramework("maps/" + mapName);
        const auto portReport = port::PortMap(fresh, api, mapName, projectRoot, options);
        if (!actorTypes.empty())
            port::zombieappearance::BindActorTypes(projectRoot, actorTypes);
        scripts = portReport.ToJson();
        if (mod::Truthy(Json{{"c", client}}, "c"))
        {
            scripts["client"] = client;
            std::set<std::string> fx;
            for (const auto& f : scripts.value("fx", Json::array()))
                fx.insert(f.get<std::string>());
            for (const auto& f : client["fx"])
                fx.insert(f.get<std::string>());
            scripts["fx"] = std::vector<std::string>(fx.begin(), fx.end());
            warnings.push_back("CLIENT_SCRIPTS the map's own client scripts run: " + std::to_string(client["modules"].size()) + " modules ported, entry " + client["entry"].get<std::string>());
            for (const auto& statement : client["dropped"])
                warnings.push_back("CLIENT_GLUE " + statement.get<std::string>() + ": started by the BO2 client main or its own port");
            for (const auto& name : client["compat"])
                warnings.push_back("CLIENT_COMPAT " + name.get<std::string>() + ": WaW client builtin T6 lacks or reads in other units; compat _waw2bo2_environment.csc");
            for (const auto& path : client["missing"])
                warnings.push_back("CLIENT_MISSING " + path.get<std::string>() + ": referenced by the map's client scripts, in no zone");
        }
        // the map's whole _zombiemode_score runs; no rules copied into BO2's scorer
        fs::remove(projectRoot / "maps/mp/waw/_waw2bo2_score_rules.gsc", e);
        if (!actorTypes.empty())
        {
            Resolver resolver(modelRoots, stock);
            const port::zombiebehavior::FindXanim find = [&](const std::string& name) { return resolver.Find("xanim", name); };
            const auto movement = port::zombiebehavior::StageActorMovement(sources, projectRoot, bo2Root, definition, mapName, &find);
            if (mod::Truthy(Json{{"m", movement}}, "m"))
            {
                scripts["actor_movement"] = movement;
                for (const auto& c : movement.value("traversal_clips", Json::array()))
                    if (std::find(xanims.begin(), xanims.end(), c.get<std::string>()) == xanims.end())
                        xanims.push_back(c.get<std::string>());
                if (mod::Truthy(movement, "native_traversal_clips"))
                    warnings.push_back("BO2_FALLBACK traversal clips " + mod::Join(movement["native_traversal_clips"].get<std::vector<std::string>>(), ", ") +
                                       ": no WaW xanim of that name; BO2's clip stays");
                for (const auto& name : movement.value("missing", Json::array()))
                    warnings.push_back("SOURCE_MOVEMENT_XANIM " + name.get<std::string>() + ": no WaW xanim in any zone dump; left out of the zombie movement state");
                for (const auto& speed : movement.value("native_states", Json::array()))
                    warnings.push_back("BO2_FALLBACK movement " + speed.get<std::string>() + ": none of the WaW clips exist; the native BO2 clips stay");
                for (const auto& state : movement.value("native_melee_states", Json::array()))
                    warnings.push_back("BO2_FALLBACK melee " + state.get<std::string>() + ": a WaW attack clip is missing; the native BO2 attacks stay");
            }
        }
        scripts["staged_xanims"] = xanims;
        // the map's window rebuild motion (replace_chunk)
        for (const auto& script : REPLACE_CHUNK_SCRIPTS)
        {
            const auto text = SourceText(sources, port::Norm(script) + ".gsc");
            if (text.empty())
                continue;
            auto timing = barriers::RepairTiming(text);
            if (!timing.is_null())
            {
                Json result{{"script", script}};
                result.update(timing);
                scripts["window_repair_timing"] = result;
                break;
            }
        }
        {
            std::vector<std::string> trees;
            for (const auto& [t, _] : coreTrees)
                trees.push_back(port::AnimationTreeName(t));
            std::sort(trees.begin(), trees.end());
            scripts["staged_animtrees"] = trees;
        }
        for (const auto& x : portReport.errors)
            errors.push_back("scripts: " + x);
        files::WriteText(projectRoot / "maps/mp/waw/_waw2bo2_assets.gsc", port::AssetsSource({}, mapName));
        files::WriteText(projectRoot / "maps/mp/waw/_waw2bo2_oneway.gsc", port::oneway::OnewaySource());
        files::WriteText(projectRoot / "maps/mp/waw" / port::zombiebehavior::ACTOR_MELEE_SCRIPT,
                         port::zombiebehavior::ActorMeleeSource(DefaultWeaponMeleeDamage(modelRoots, stock, modToolsSource, warnings)));
        {
            std::vector<std::string> names(portReport.unsupported.order.begin(), portReport.unsupported.order.end());
            std::sort(names.begin(), names.end());
            for (const auto& name : names)
            {
                const auto& where = *portReport.unsupported.Find(name);
                warnings.push_back("UNSUPPORTED_GSC_API " + (StartsWith(name, "GSC ") ? name.substr(4) : name) + " (" + std::to_string(where.size()) + " uses, first " + where[0] +
                                   "): stubbed, reports at runtime");
            }
        }
        {
            std::set<std::string> known;
            for (const auto& a : animtrees)
                known.insert(Lower(a));
            for (const auto& [t, _] : coreTrees)
                known.insert(t);
            std::vector<std::string> trees(portReport.animtrees.order.begin(), portReport.animtrees.order.end());
            std::sort(trees.begin(), trees.end());
            for (const auto& tree : trees)
            {
                if (known.count(Lower(tree)))
                    continue;
                const auto& users = *portReport.animtrees.Find(tree);
                std::set<std::string> unique(users.begin(), users.end());
                warnings.push_back("UNSUPPORTED_XANIM animtree " + tree + " used by " + mod::Join(std::vector<std::string>(unique.begin(), unique.end()), ", ") +
                                   ": WaW animations are not converted yet");
            }
        }
        warnings.push_back("scripts: " + std::to_string(portReport.ported.size()) + " WaW scripts ported, " + std::to_string(portReport.extracted.size()) +
                           " framework functions extracted, " + std::to_string(portReport.fx.size()) + " FX names referenced");
        if (!portReport.coreOverrides.empty())
            warnings.push_back("scripts: the map overrides WaW framework scripts BO2 replaces with its own (behaviour changes there are not ported): " +
                               mod::Join(portReport.coreOverrides, ", "));
        // models the scripts precache / set / attach, in the emitted code
        static const regex::Regex modelCall("\\b(?:waw_)?(?:precachemodel|setmodel|setviewmodel|attach)\\s*\\(\\s*\"([^\"]+)\"", regex::IGNORECASE);
        static const regex::Regex precacheCall("\\b(?:waw_)?precachemodel\\s*\\(\\s*\"([^\"]+)\"", regex::IGNORECASE);
        static const regex::Regex shaderCall("\\b(?:precacheshader|setshader)\\s*\\(\\s*\"([^\"]+)\"", regex::IGNORECASE);
        // only a port that still extracts framework functions writes the core script
        const auto corePath = projectRoot / "maps/mp/waw/_waw2bo2_core.gsc";
        const auto coreText = mod::IsFile(corePath) ? files::ReadText(corePath) : std::string();
        std::set<std::string> wanted;
        for (const auto& m : FindAllGroup(modelCall, coreText))
            wanted.insert(m);
        std::vector<std::string> portedTexts{coreText};
        for (const auto& path : portReport.ported)
        {
            const auto text = SourceText(sources, path + ".gsc");
            for (const auto& m : FindAllGroup(modelCall, text))
                wanted.insert(m);
            if (StartsWith(path, "xmodelalias\\"))
                for (const auto& t : gsc::Tokenize(text))
                    if (t.kind == gsc::Kind::String)
                        wanted.insert(t.text.substr(1, t.text.size() - 2));
            const auto* own = sources.text->Find(path + ".gsc");
            portedTexts.push_back(own ? *own : std::string());
        }
        auto wrapped = WrappedModelLiterals(portedTexts);
        {
            // stock_wrapped_models: wrapped literals of stock scripts the map does not override
            std::vector<std::string> texts;
            for (const auto& path : portReport.ported)
                texts.push_back(SourceText(sources, path + ".gsc"));
            Resolver local(modelRoots, nullptr);
            for (const auto& name : WrappedModelLiterals(texts))
                if (local.Find("xmodel", name))
                    wrapped.insert(name);
        }
        wanted.insert(wrapped.begin(), wrapped.end());
        std::set<std::string> stockModels;
        if (api.stockAssets.count("xmodel"))
            stockModels = api.stockAssets.at("xmodel");
        if (stockPerks)
        {
            // BO2's perk machine models come from mod.ff
            for (const auto& m : port::stockperks::MachineModels(bo2Root))
            {
                wanted.erase(m);
                stockModels.insert(Lower(m));
            }
        }
        // recover_script_models: runtime model dependencies through the complete WaW lookup
        const auto models = bridge::RecoverScriptModels(scripts, warnings, wanted, modelRoots, stock, modToolsSource);
        std::set<std::string> missing;
        for (const auto& name : wanted)
            if (!models.count(name) && !stockModels.count(Lower(name)))
                missing.insert(name);
        Json guarded = Json::array();
        for (const auto& path : files::RGlob(projectRoot / "maps/mp/waw", ".gsc"))
        {
            const auto [source, names] = port::GuardMissingModelCalls(files::ReadText(path), missing);
            if (!names.empty())
            {
                files::WriteText(path, source);
                for (const auto& name : names)
                    guarded.push_back(Json{{"script", Generic(path.lexically_relative(projectRoot))}, {"model", name}});
            }
        }
        scripts["guarded_missing_model_calls"] = guarded;
        for (const auto& name : wanted)
            if (!models.count(name) && !stockModels.count(Lower(name)))
                warnings.push_back("UNSUPPORTED_ASSET xmodel " + name + ": used by the map scripts, absent from the supplied WaW zones and searched WaW sources");
        // the named models the scripts precache, in the first frame
        std::set<std::string> precached;
        for (const auto& path : portReport.ported)
        {
            const auto* own = sources.text->Find(path + ".gsc");
            for (const auto& m : FindAllGroup(precacheCall, own ? *own : std::string()))
                precached.insert(m);
        }
        for (const auto& m : FindAllGroup(precacheCall, coreText))
            precached.insert(m);
        precached.insert(models.begin(), models.end());
        precached.insert(wrapped.begin(), wrapped.end());
        std::vector<std::string> precachedList;
        for (const auto& m : precached)
            if (models.count(m) || stockModels.count(Lower(m)))
                precachedList.push_back(m);
        files::WriteText(projectRoot / "maps/mp/waw/_waw2bo2_precache.gsc", port::PrecacheSource(precachedList));
        scripts["precached_models"] = precachedList;
        // HUD materials the scripts precache or draw
        std::set<std::string> shaders;
        for (const auto& m : FindAllGroup(shaderCall, files::ReadText(port::CompatDir() / "_waw2bo2_compat.gsc")))
            shaders.insert(m);
        std::set<std::string> sourceShaders;
        for (const auto& m : FindAllGroup(shaderCall, coreText))
            sourceShaders.insert(m);
        const auto builtinMaterials = [&](const std::string& text)
        {
            for (const auto& [b, m] : ENGINE_BUILTIN_MATERIALS)
                if (regex::Regex("\\b" + b + "\\s*\\(", regex::IGNORECASE).Search(text))
                    shaders.insert(m);
        };
        std::vector<std::string> shaderTexts;
        for (const auto& path : portReport.ported)
        {
            const auto* own = sources.text->Find(path + ".gsc");
            auto text = own && !own->empty() ? *own : (sources.stock->Find(path + ".gsc") ? *sources.stock->Find(path + ".gsc") : std::string());
            for (const auto& m : FindAllGroup(shaderCall, text))
                sourceShaders.insert(m);
            builtinMaterials(text);
            shaderTexts.push_back(std::move(text));
        }
        builtinMaterials(coreText);
        // materials named through a helper's parameter (harrybo21's perk icons: PrecacheShader( perk_shader ))
        for (const auto& m : WrappedLiterals(shaderTexts, "precacheshader|setshader"))
            sourceShaders.insert(m);
        shaders.insert(sourceShaders.begin(), sourceShaders.end());
        std::set<std::string> stockMaterials;
        if (api.stockAssets.count("material"))
            stockMaterials = api.stockAssets.at("material");
        const std::set<std::string> wawHud(portReport.wawHudMaterials.begin(), portReport.wawHudMaterials.end());
        Json hud = Json::array();
        for (const auto& name : shaders)
        {
            bool wawHas = false;
            for (const auto& r : modelRoots)
                wawHas |= fs::exists(r / assets::MaterialPath(name), e);
            if (stockMaterials.count(Lower(name)) && !wawHud.count(name) && !(sourceShaders.count(name) && wawHas))
                continue;
            if (wawHas)
                hud.push_back(name);
            else
                warnings.push_back("UNSUPPORTED_ASSET material " + name + ": drawn by the map scripts, not in any WaW zone dump nor a stock BO2 zone");
        }
        scripts["hud_materials"] = hud;
        return finish(models);
    }

} // namespace w2b::pipeline
