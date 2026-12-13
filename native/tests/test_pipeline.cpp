// build-mod helpers against expected csv parses and mod zones.
#include "audio/convert.h"
#include "core/files.h"
#include "pipeline/hud_menus.h"
#include "pipeline/impact_table.h"
#include "pipeline/ingame_menus.h"
#include "pipeline/script_menus.h"
#include "pipeline/actor_trees.h"
#include "pipeline/bridge_inventory.h"
#include "pipeline/csvtable.h"
#include "pipeline/geometry_materials.h"
#include "pipeline/modzone.h"
#include "gsc/port/api.h"
#include "gsc/port/generators.h"
#include "pipeline/animtree_check.h"
#include "pipeline/client_stage.h"
#include "pipeline/rumbles.h"
#include "gsc/port/rewrites.h"
#include "gsc/port/sources.h"
#include "gsc/port/t6api.h"
#include "gsc/port/translator.h"
#include "gsc/port/staging.h"
#include "gsc/port/zombiebehavior.h"
#include "gsc/tokens.h"
#include "mapents/entities.h"
#include "models/identities.h"
#include "models/models.h"
#include "physics/physics.h"
#include "visions/visions.h"
#include "textures/dds.h"
#include "textures/iwi6.h"
#include "weapons/skeleton.h"
#include "weapons/stage.h"
#include "weapons/weapon.h"
#include "world/grid_stage.h"
#include "world/light_grid.h"
#include "world/render_world.h"

#include <catch2/catch_test_macros.hpp>

#include <random>

using namespace w2b::pipeline;

TEST_CASE("Imported script animtrees are staged and listed in mod.ff", "[pipeline]")
{
    namespace fs = std::filesystem;
    using w2b::files::WriteText;
    using w2b::gsc::port::StageDiagnostics;
    using w2b::gsc::port::StageImportedScriptAnimtrees;
    struct Fixture
    {
        fs::path root = fs::temp_directory_path() / ("w2b-script-trees-" + std::to_string(std::random_device{}()));
        bool created = fs::create_directory(root);
        ~Fixture()
        {
            if (created)
            {
                std::error_code error;
                fs::remove_all(root, error);
            }
        }
    } fixture;
    REQUIRE(fixture.created);
    const auto root = fixture.root / "stage";
    const auto bo2 = fixture.root / "bo2";
    const std::vector<std::string> scripts{"maps/mp/waw/a.gsc", "clientscripts/mp/waw/b.csc", "maps/mp/stock.gsc"};
    WriteText(root / scripts[0], "#using_animtree( \"vehicles\" );\n// #using_animtree( \"ignored\" );\n"
                                "/* #using_animtree( \"ignored2\" ); */\n#using_animtree( \"waw2bo2_box\" );\n");
    WriteText(root / scripts[1], "#using_animtree( \"vehicles\" );\n#using_animtree( \"custom\" );\n");
    WriteText(root / scripts[2], "#using_animtree( \"stock\" );\n");
    WriteText(bo2 / "raw/animtrees/vehicles.atr", "vehicle_anim\n");
    WriteText(bo2 / "raw/animtrees/custom.atr", "stock_anim\n");
    WriteText(root / "animtrees/custom.atr", "staged_anim\n");
    WriteText(root / "animtrees/waw2bo2_box.atr", "converted_anim\n");
    const std::string manifest = "rawfile,animtrees/waw2bo2_box.atr\n";
    StageDiagnostics diagnostics;
    const auto entries = StageImportedScriptAnimtrees(root, bo2, scripts, manifest, diagnostics);
    REQUIRE(diagnostics.errors.empty());
    REQUIRE(entries == std::vector<std::string>{"rawfile,animtrees/custom.atr", "rawfile,animtrees/vehicles.atr"});
    CHECK(w2b::files::ReadText(root / "animtrees/vehicles.atr") == "vehicle_anim\n");
    CHECK(w2b::files::ReadText(root / "animtrees/custom.atr") == "staged_anim\n");
    CHECK(StageImportedScriptAnimtrees(root, bo2, scripts, manifest + entries[0] + "\n" + entries[1] + "\n", diagnostics).empty());
    WriteText(root / scripts[1], "#using_animtree( \"missing\" );\n");
    StageImportedScriptAnimtrees(root, bo2, scripts, manifest, diagnostics);
    REQUIRE(diagnostics.errors.size() == 1);
    CHECK(diagnostics.errors.front().find("animtrees/missing.atr") != std::string::npos);
}

TEST_CASE("Bridge inventory preserves weapon include matching and source names", "[pipeline]")
{
    namespace fs = std::filesystem;
    using w2b::files::WriteText;
    using w2b::util::Json;
    struct Fixture
    {
        fs::path root = fs::temp_directory_path() / ("w2b-inventory-" + std::to_string(std::random_device{}()));
        bool created = fs::create_directory(root);
        ~Fixture()
        {
            if (!created)
                return;
            std::error_code error;
            for (const auto* name : {"entities.json", "maps/source.gsc", "maps/utf8.gsc", "weapons/compiled", "soundaliases/hit.w2bsnd.json",
                                     "xmodel/sub/tree.json", "maps", "weapons", "soundaliases", "xmodel/sub", "xmodel"})
                fs::remove(root / name, error);
            fs::remove(root, error);
        }
    } fixture;
    const auto& root = fixture.root;
    REQUIRE(fixture.created);
    WriteText(root / "entities.json", R"({"entities":[{"classname":"weapon_world"},{"classname":"misc_turret","weaponinfo":"turret"}]})");
    WriteText(root / "maps/source.gsc", "include_weapon(\"\"); xinclude_weapon(\"ignored\"); INCLUDE_WEAPON \n(\t\"mixed\");\n");
    WriteText(root / "maps/utf8.gsc", "\xC4\xB0NCLUDE_WEAPON(\"unicode\");");
    WriteText(root / "weapons/compiled", "WEAPONFILE\\data");
    WriteText(root / "soundaliases/hit.w2bsnd.json", "{}");
    WriteText(root / "xmodel/sub/tree.json", "{}");

    std::vector<std::string> warnings;
    const auto inventory = BridgeInventory({root}, {root}, root / "entities.json", {"ignored", "mixed", "unicode", "turret", "world"}, warnings);
    CHECK(inventory.compiledWeapons == std::set<std::string>{"compiled", "mixed", "turret", "unicode", "world"});
    CHECK(inventory.zoneSounds == std::set<std::string>{"hit"});
    CHECK(inventory.shippedModels == std::set<std::string>{"sub/tree"});
    CHECK(warnings.size() == 4);
}

TEST_CASE("Bridge geometry resolves vertex layers by stride and generated layer count", "[pipeline]")
{
    w2b::world::RenderWorld world;
    world.layerData.resize(57);
    const auto surface = [](int index, std::string name, int offset)
    {
        w2b::world::WorldSurface result{};
        result.index = index;
        result.material = std::move(name);
        result.vertexCount = 1;
        result.layerOffset = offset;
        result.layerFormat = 0xff;
        return result;
    };
    world.surfaces = {surface(0, "inferred", 0), surface(1, "*20_21_22", 8),
                      surface(2, "*30_31_32_33", 32), surface(3, "unresolved", 56)};
    auto warnings = w2b::util::Json::array();
    const auto materials = PlanGeometryMaterials(world, {}, nullptr, warnings);
    CHECK(world.surfaces[0].layerFormat == 1);
    CHECK(world.surfaces[1].layerFormat == 5);
    CHECK(world.surfaces[2].layerFormat == 6);
    CHECK(world.surfaces[3].layerFormat == 0xff);
    CHECK(materials.blendWeights.empty());
    CHECK(warnings == w2b::util::Json::array({"world vertex format unknown for ['unresolved']; layers dropped"}));
}

TEST_CASE("csv.writer QUOTE_MINIMAL", "[pipeline]")
{
    // csv.writer(s, lineterminator="\n").writerows(rows)
    const CsvRows rows{{"a", "b,c", "d\"e", ""}, {""}, {}, {"x\ny", "  sp"}};
    CHECK(CsvText(rows, "\n") == "a,\"b,c\",\"d\"\"e\",\n\"\"\n\n\"x\ny\",  sp\n");
}

TEST_CASE("csv.reader default dialect", "[pipeline]")
{
    // list(csv.reader(io.StringIO(text)))
    const auto rows = ReadCsv("a,\"b,\"\"c\"\nx,\"y\nz\"q\n\n,\n");
    const CsvRows expected{{"a", "b,\"c"}, {"x", "y\nzq"}, {}, {"", ""}};
    CHECK(rows == expected);
    CHECK(ReadCsv("a,b\r\nc") == CsvRows{{"a", "b"}, {"c"}});
}

TEST_CASE("map name key", "[pipeline]")
{
    CHECK(MapNameKey("zm_cc2_waw") == "WAW_ZM_CC2_WAW");
    // over 31 characters with _CAPS: sha1(project)[:16].upper()
    CHECK(MapNameKey("zm_a_very_long_custom_map_name_waw") == "WAW_64B96584E09A8AAE");
}

TEST_CASE("unavailable weapons pair upgrades", "[pipeline]")
{
    const auto names = UnavailableWeapons({"weapon,mp/ray_gun_zm  <- Could not load", "xmodel,foo  <- x", "weapon,tesla_upgraded_zm  <- y"});
    CHECK(names == std::set<std::string>{"ray_gun_zm", "ray_gun_upgraded_zm", "tesla_upgraded_zm", "tesla_zm"});
}

TEST_CASE("mod ipak range opens after the header", "[pipeline]")
{
    CHECK(OpenModIpakFirst(">game,T6\n// c\nweapon,a\n", {">ipak,pack"}) == ">game,T6\n// c\n>level.ipak_read,pack\n>ipak,pack\nweapon,a\n");
    CHECK(OpenModIpakFirst("x\n", {}) == "x\n");
}

TEST_CASE("native tree animations skip groups and comments", "[pipeline]")
{
    // Group names open a block; comments and repeats are dropped; order is kept.
    const std::string tree = "// header comment\nbody\n{\n\tzombie_walk // trailing\n\tzombie_run\n\tzombie_walk\n}\nlegs\n  {\n\tdog_idle\n}\n";
    CHECK(NativeTreeAnimations(tree) == std::vector<std::string>{"zombie_walk", "zombie_run", "dog_idle"});
}

TEST_CASE("weapon numbers read as WaW's atoi/atof", "[pipeline]")
{
    w2b::weapons::Schema schema{{"meleeDelay", "CSPFT_MILLISECONDS"}, {"clipSize", "CSPFT_INT"}, {"damage", "CSPFT_FLOAT"}};
    w2b::weapons::InfoFields source;
    source.fields = {{"meleeDelay", "0..05"}, {"clipSize", "12 rounds"}, {"damage", "0.5"}};
    const auto weapon = w2b::weapons::Convert("w", source, schema, schema);
    CHECK(*weapon.fields.Find("meleeDelay") == "0");
    CHECK(*weapon.fields.Find("clipSize") == "12");
    CHECK(*weapon.fields.Find("damage") == "0.5");
    CHECK(weapon.translations.contains("meleeDelay"));
    CHECK_FALSE(weapon.translations.contains("damage"));
}

TEST_CASE("a weapon with its own melee melees with itself", "[pipeline]")
{
    const auto melee = [](std::string inventory, std::string animation, std::string damage)
    {
        w2b::weapons::InfoFields source;
        source.fields = {{"inventoryType", inventory}, {"idleAnim", "idle"}, {"meleeAnim", animation}, {"meleeDamage", damage}};
        w2b::weapons::Weapon weapon;
        w2b::weapons::ApplyWeaponDefaults(weapon, source, {});
        return weapon;
    };
    for (const auto* inventory : {"primary", "item", "altmode"})
    {
        const auto weapon = melee(inventory, "knife_slash", "150");
        REQUIRE(weapon.fields.Find("useAsMelee"));
        CHECK(*weapon.fields.Find("useAsMelee") == "1");
    }
    for (const auto& weapon : {melee("primary", "", "150"), melee("primary", "idle", "150"), melee("primary", "knife_slash", "0")})
    {
        CHECK_FALSE(weapon.fields.Find("useAsMelee"));
        CHECK(weapon.translations.contains("useAsMelee"));
    }
}

TEST_CASE("vision values scan as WaW's sscanf", "[pipeline]")
{
    using w2b::visions::ScanFloats;
    CHECK(ScanFloats("1 1.1 .9", 3) == std::vector<double>{1, 1.1, .9});
    CHECK(ScanFloats("1 1 1 1", 3) == std::vector<double>{1, 1, 1});
    CHECK(ScanFloats("1.0.5 2", 3) == std::vector<double>{1, .5, 2});
    CHECK(ScanFloats("0.O458", 1) == std::vector<double>{0});
    CHECK(ScanFloats("1 1", 3).empty());
    CHECK(ScanFloats("1, 1, 1", 3).empty());
    CHECK(ScanFloats("", 1).empty());
}

TEST_CASE("a script ends at its NUL", "[pipeline]")
{
    const std::string text("main()\n{\n}\n\0\0garbage", 20);
    CHECK(w2b::gsc::Emit(w2b::gsc::Tokenize(text)) == "main()\n{\n}\n");
}

TEST_CASE("an animation reference is told from modulo", "[pipeline]")
{
    const auto names = [](const std::string& text) { return w2b::gsc::port::AnimationNames(w2b::gsc::Tokenize(text)); };
    CHECK(names("if ( a == %b && c != %d ) e = f % g + h[1] % i;") == std::set<std::string>{"b", "d"});
    CHECK(names("return %a; x = ( %b ); y = 3 % c; z = \"s\" % d;") == std::set<std::string>{"a", "b"});
}

TEST_CASE("the map's player damage callback leaves T6's engine callback to compat", "[pipeline]")
{
    w2b::gsc::port::SetCompatDir(W2B_COMPAT_DIR);
    auto tokens = w2b::gsc::Tokenize("f() { level.callbackPlayerDamage = ::g; self [[level.callbackPlayerDamage]]( a ); }");
    CHECK(w2b::gsc::port::RenameLevelFields(tokens) == 2);
    const auto text = w2b::gsc::Emit(tokens);
    CHECK(text.find("level.waw_callbackplayerdamage = ::g") != std::string::npos);
    CHECK(text.find("[[level.waw_callbackplayerdamage]]") != std::string::npos);
}

TEST_CASE("a player's spawn method stays T6's ClientSpawn while an entity spawn goes through compat", "[pipeline]")
{
    // the compat wrapper spawns an entity; on a player it would skip ClientSpawn and the
    // per-life state it sets (t6zm.exe 0x825D30 -> sub_61F2A0), so the use press never fired
    w2b::gsc::port::SetCompatDir(W2B_COMPAT_DIR);
    w2b::gsc::port::Sources sources({}, {}, std::nullopt, {});
    w2b::gsc::port::T6Api api;
    api.builtins["spawn"] = {2, 7};
    api.methods["spawn"] = {2, 3};
    w2b::gsc::port::PortReport report;
    w2b::gsc::port::Translator translator(sources, api, report);
    CHECK_FALSE(translator.ResolveBuiltin("spawn", 2, "test", {}, true).has_value());
    CHECK(translator.ResolveBuiltin("spawn", 2, "test", {}, false) == "maps\\mp\\waw\\_waw2bo2_compat::waw_spawn");
    CHECK(translator.ResolveBuiltin("spawn", 5, "test", {}, std::nullopt) == "maps\\mp\\waw\\_waw2bo2_compat::waw_spawn");
}

TEST_CASE("a goal with a yaw goes through compat, which sends WaW's orientdone", "[pipeline]")
{
    // T6's stop handler (t6zm.exe 0x8FE980) never sets the flag its orientdone sender reads
    w2b::gsc::port::SetCompatDir(W2B_COMPAT_DIR);
    w2b::gsc::port::Sources sources({}, {}, std::nullopt, {});
    w2b::gsc::port::T6Api api;
    api.methods["setgoalpos"] = {1, 2};
    w2b::gsc::port::PortReport report;
    w2b::gsc::port::Translator translator(sources, api, report);
    CHECK(translator.ResolveBuiltin("setgoalpos", 2, "test", {}, true) == "maps\\mp\\waw\\_waw2bo2_compat::waw_setgoalpos");
    // a goal without a yaw ends the wait of the one before
    CHECK(translator.ResolveBuiltin("setgoalpos", 1, "test", {}, true) == "maps\\mp\\waw\\_waw2bo2_compat::waw_setgoalpos");
}

TEST_CASE("server and client register the same animtrees in the same order", "[pipeline]")
{
    const auto folder = std::filesystem::temp_directory_path() / "w2b_level_entry";
    std::filesystem::remove_all(folder);
    w2b::gsc::port::SetCompatDir(W2B_COMPAT_DIR);
    w2b::gsc::port::WriteLevelEntry(folder / "maps/mp/zm_test.gsc", folder, "nazi_zombie_test", {"waw2bo2_vehicles"});
    const auto server = w2b::files::ReadText(folder / "maps/mp/waw/_waw2bo2_animtrees.gsc");
    CHECK(server.find("waw2bo2_vehicles") < server.find("fxanim_props"));
    CHECK(w2b::files::ReadText(folder / w2b::gsc::port::CLIENT_ANIMTREES) == server);
    std::filesystem::remove_all(folder);
}

TEST_CASE("SetAnimKnob, which T6's scripts lack, goes to compat", "[pipeline]")
{
    w2b::gsc::port::SetCompatDir(W2B_COMPAT_DIR);
    w2b::gsc::port::Sources sources({}, {}, std::nullopt, {});
    const w2b::gsc::port::T6Api api;
    w2b::gsc::port::PortReport report;
    w2b::gsc::port::Translator translator(sources, api, report);
    CHECK(translator.ResolveBuiltin("setanimknob", 4, "test", {}, true) == "maps\\mp\\waw\\_waw2bo2_compat::waw_setanimknob");
}

TEST_CASE("a script's effects include those a helper loads through a variable", "[pipeline]")
{
    const auto effects = w2b::gsc::port::EffectNames("f() { level._effect[\"a\"] = LoadFX( \"env/fire/fx_a\" ); // loadfx( \"dev/fx_b\" )\n"
                                                     "set_pre_explosion( \"dest_truck\", \"destructibles/fx_Fire\" ); }");
    CHECK(effects.loaded == std::set<std::string>{"env/fire/fx_a"});
    CHECK(effects.named == std::set<std::string>{"destructibles/fx_Fire"});
}

TEST_CASE("a window keeps WaW's boards while the map's entities fit T6", "[pipeline]")
{
    using namespace w2b::mapents;
    const auto barriers = [](const std::size_t others) {
        MapEntities entities{{{"classname", "worldspawn"}},
                             {{"classname", "script_struct"}, {"targetname", "exterior_goal"}, {"target", "window"}, {"origin", "0 0 0"}},
                             {{"classname", "script_brushmodel"}, {"targetname", "window"}, {"model", "*1"}, {"origin", "0 0 0"}}};
        for (std::size_t i = 0; i < others; ++i)
            entities.push_back({{"classname", "script_origin"}, {"origin", "0 0 0"}});
        const auto converted = Convert(std::move(entities), "zm_test", {}, {}, "");
        return std::ranges::count_if(converted.entities, [](const MapEntity& entity) { return Field(entity, "classname").starts_with("zbarrier_"); });
    };
    CHECK(barriers(10) == 0);
    CHECK(barriers(500) == 1);
}

TEST_CASE("the actor glue leaves the map's damage callbacks to WaW's own spawner", "[pipeline]")
{
    // _spawner threads _gameskill::auto_adjust_enemy_death_detection, which calls
    // global_damage_func; a second listener in the glue scores each hit twice
    const auto glue = w2b::gsc::port::zombiebehavior::ActorGlueSource({});
    CHECK(glue.find("waw_global_damage_func") == std::string::npos);
    CHECK(glue.find("waittill( \"damage\"") == std::string::npos);
}

TEST_CASE("an actor's WaW melee damage is undefined without the default weapon's data", "[pipeline]")
{
    using w2b::gsc::port::zombiebehavior::ActorMeleeSource;
    CHECK(ActorMeleeSource(150).find("return 150;") != std::string::npos);
    CHECK(ActorMeleeSource(std::nullopt).find("return undefined;") != std::string::npos);
}

TEST_CASE("an animated model keeps several root bones", "[pipeline]")
{
    const auto model = [] {
        return w2b::util::Json{{"nodes", {{{"name", "tag_weapon"}}, {{"name", "j_gun"}, {"children", {2}}}, {{"name", "tag_flash"}}}},
                               {"skins", {{{"joints", {0, 1, 2}}}}},
                               {"meshes", {{{"primitives", {{{"attributes", {{"POSITION", 0}, {"JOINTS_0", 1}, {"WEIGHTS_0", 2}}}}}}}}}};
    };
    auto animated = model(), rigid = model();
    CHECK_FALSE(w2b::models::StripBadSkins(animated, false));
    CHECK(animated == model());
    CHECK(w2b::models::StripBadSkins(rigid, true));
    CHECK_FALSE(rigid.contains("skins"));
    CHECK(w2b::weapons::PrepareSkeleton(animated, false).empty());
    CHECK(animated == model());
}

TEST_CASE("skinned surfaces go first so the mod tools linker's vertex bases fit", "[pipeline]")
{
    // mesh 0: one triangle on bone 0 (rigid); mesh 1: a triangle across bones 0 and 1 (skinned)
    std::string bytes;
    const auto put = [&](const auto& value) { bytes.append(reinterpret_cast<const char*>(&value), sizeof value); };
    for (const std::uint16_t index : {0, 1, 2, 3, 4, 5})
        put(index);
    for (const std::uint8_t bone : {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0})
        put(bone);
    for (int v = 0; v < 6; ++v)
        for (const float weight : {1.0f, 0.0f, 0.0f, 0.0f})
            put(weight);
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string encoded;
    for (std::size_t i = 0; i < bytes.size(); i += 3)
    {
        const auto chunk = static_cast<unsigned char>(bytes[i]) << 16 | (i + 1 < bytes.size() ? static_cast<unsigned char>(bytes[i + 1]) << 8 : 0) |
                           (i + 2 < bytes.size() ? static_cast<unsigned char>(bytes[i + 2]) : 0);
        encoded += alphabet[chunk >> 18 & 63];
        encoded += alphabet[chunk >> 12 & 63];
        encoded += i + 1 < bytes.size() ? alphabet[chunk >> 6 & 63] : '=';
        encoded += i + 2 < bytes.size() ? alphabet[chunk & 63] : '=';
    }
    const auto model = [&] {
        using Json = w2b::util::Json;
        const auto primitive = [](int indices) {
            return Json{{"indices", indices}, {"attributes", {{"POSITION", 4}, {"JOINTS_0", 2}, {"WEIGHTS_0", 3}}}};
        };
        return Json{{"buffers", {{{"uri", "data:application/octet-stream;base64," + encoded}}}},
                    {"bufferViews", {{{"buffer", 0}, {"byteOffset", 0}, {"byteLength", 12}}, {{"buffer", 0}, {"byteOffset", 12}, {"byteLength", 24}},
                                     {{"buffer", 0}, {"byteOffset", 36}, {"byteLength", 96}}}},
                    {"accessors", {{{"bufferView", 0}, {"componentType", 5123}, {"type", "SCALAR"}, {"count", 3}},
                                   {{"bufferView", 0}, {"byteOffset", 6}, {"componentType", 5123}, {"type", "SCALAR"}, {"count", 3}},
                                   {{"bufferView", 1}, {"componentType", 5121}, {"type", "VEC4"}, {"count", 6}},
                                   {{"bufferView", 2}, {"componentType", 5126}, {"type", "VEC4"}, {"count", 6}},
                                   {{"bufferView", 2}, {"componentType", 5126}, {"type", "VEC3"}, {"count", 6}}}},
                    {"meshes", {{{"primitives", {primitive(0)}}}, {{"primitives", {primitive(1)}}}}},
                    {"nodes", {{{"name", "skel"}, {"children", {1, 2}}}, {{"name", "surf0"}, {"mesh", 0}}, {{"name", "surf1"}, {"mesh", 1}}}}};
    };
    auto fits = model();
    CHECK(w2b::weapons::OrderSurfacesForLinker(fits, 3, 6));
    CHECK(fits["nodes"][0]["children"] == w2b::util::Json{2, 1});
    auto tooMany = model();
    CHECK_FALSE(w2b::weapons::OrderSurfacesForLinker(tooMany, 2, 6));
    CHECK(tooMany == model());
}

TEST_CASE("a weapon model's cosmetic cull level is dropped, other flags refused", "[pipeline]")
{
    using Json = w2b::util::Json;
    auto cosmetic = Json::parse(R"({"flags": 16})"); // Insel der Toten's BO3 perk bottle view model
    w2b::weapons::TranslateModelFlags(cosmetic);
    CHECK(cosmetic["flags"] == 0);
    auto plain = Json::parse(R"({"flags": 0})");
    w2b::weapons::TranslateModelFlags(plain);
    CHECK(plain["flags"] == 0);
    auto other = Json::parse(R"({"flags": 18})");
    CHECK_THROWS(w2b::weapons::TranslateModelFlags(other));
}

TEST_CASE("a weapon named like a model keeps its name outside model calls", "[pipeline]")
{
    const w2b::models::ModelNames renamed{{"nsz_ww", "waw_world_model/nsz_ww"}, {"crate", "waw_world_model/crate"}};
    const std::set<std::string, std::less<>> weapons{"nsz_ww"};
    const std::string source = "f()\n{\n\tadd_zombie_weapon( \"nsz_ww\", 5000 );\n\tif ( weapon == \"nsz_ww\" )\n\t\tself setmodel( \"nsz_ww\" );\n"
                               "\tprecachemodel( \"crate\" );\n\tx = \"crate\";\n}\n";
    const auto out = w2b::models::RewriteModelLiterals(source, renamed, weapons);
    CHECK(out.find("add_zombie_weapon( \"nsz_ww\"") != std::string::npos);
    CHECK(out.find("weapon == \"nsz_ww\"") != std::string::npos);
    CHECK(out.find("setmodel( \"waw_world_model/nsz_ww\" )") != std::string::npos);
    CHECK(out.find("precachemodel( \"waw_world_model/crate\" )") != std::string::npos);
    CHECK(out.find("x = \"waw_world_model/crate\"") != std::string::npos);
}

TEST_CASE("a non-finite hitbox sphere becomes its box's", "[pipeline]")
{
    w2b::util::Json model{{"boneInfo",
                           {{{"bone", "a"}, {"mins", {-1, -2, -2}}, {"maxs", {1, 2, 2}}, {"offset", {0, 0, 0}}, {"radiusSquared", nullptr}},
                            {{"bone", "b"}, {"mins", {nullptr, 0, 0}}, {"maxs", {1, 1, 1}}, {"offset", {0, 0, 0}}, {"radiusSquared", 4.0}},
                            {{"bone", "c"}, {"mins", {0, 0, 0}}, {"maxs", {1, 1, 1}}, {"offset", {0, 0, 0}}, {"radiusSquared", 3.0}},
                            {{"bone", "d"}, {"mins", {0, 0, 0}}, {"maxs", {1e33, 1, 1}}, {"offset", {0, 0, 0}}, {"radiusSquared", nullptr}}}}};
    const auto untouched = model["boneInfo"][2];
    CHECK(w2b::models::RepairHitboxes(model) == 3);
    CHECK(std::isfinite(static_cast<float>(model["boneInfo"][3]["radiusSquared"].get<double>())));
    CHECK(model["boneInfo"][0]["radiusSquared"].get<double>() == 9.0);
    CHECK(model["boneInfo"][1]["radiusSquared"].get<double>() == 0.0);
    CHECK(model["boneInfo"][1]["maxs"] == w2b::util::Json::array({0.0, 0.0, 0.0}));
    CHECK(model["boneInfo"][2] == untouched);
}

TEST_CASE("notetrack sounds pair words across lines", "[pipeline]")
{
    w2b::weapons::Schema schema{{"notetrackSoundMap", "WFT_NOTETRACKSOUNDMAP"}};
    w2b::weapons::InfoFields source;
    source.fields = {{"notetrackSoundMap", "\n\nsndnt#a mag_out\n\nsndnt#b\nmag_in\nhideTags\n"}};
    const auto weapon = w2b::weapons::Convert("w", source, schema, schema);
    CHECK(*weapon.fields.Find("notetrackSoundMap") == "sndnt#a waw/mag_out\nsndnt#b waw/mag_in");
}

TEST_CASE("weapon info strings read as WaW's Info_ValueForKey", "[pipeline]")
{
    const auto file = std::filesystem::temp_directory_path() / "w2b_info_test";
    w2b::files::WriteText(file, "WEAPONFILE\\clipSize\\8\\\\\\\\\\damage\\5\\clipSize\\9\\tail");
    const auto fields = w2b::weapons::ReadInfo(file);
    std::filesystem::remove(file);
    CHECK(*fields.Find("clipSize") == "8");
    CHECK(*fields.Find("damage") == "5");
    CHECK(fields.fields.size() == 2);
}

TEST_CASE("WaW's bus count stops at the driver's first unnamed bus slot", "[pipeline]")
{
    const auto file = std::filesystem::temp_directory_path() / "w2b_bus_globals.json";
    w2b::files::WriteText(file, R"({"buses":[{"index":1,"name":"music"},{"index":0,"name":"full_vol"},)"
                                R"({"index":2,"name":""},{"index":3,"name":"ui"}]})");
    const auto names = w2b::pipeline::WawBusNames(file);
    std::filesystem::remove(file);
    CHECK(names == std::vector<std::string>{"full_vol", "music"});
}

TEST_CASE("a guard on a dvar nothing sets folds", "[pipeline]")
{
    const std::set<std::string> assigned, unset{"nightmare_mode"};
    const auto fold = [&](const std::vector<std::string>& words) { return w2b::gsc::port::zombiebehavior::FoldLevelGuard(words, "m", &assigned, &unset); };
    CHECK(fold({"getdvarint", "(", "\"nightmare_mode\"", ")", "==", "0"}).value());
    CHECK_FALSE(fold({"getdvarint", "(", "\"nightmare_mode\"", ")", "==", "1"}).value());
    CHECK_FALSE(fold({"getdvar", "(", "\"nightmare_mode\"", ")", "==", "\"1\""}).value());
    CHECK_FALSE(fold({"getdvarint", "(", "\"nightmare_mode\"", ")"}).value());
    CHECK_FALSE(fold({"getdvarint", "(", "\"other\"", ")", "==", "0"}).has_value());
}

TEST_CASE("static model palettes share when the index range is full", "[pipeline]")
{
    using w2b::world::gridPaletteSize;
    const auto palettes = [](std::initializer_list<int> values) {
        std::vector<std::uint8_t> bytes;
        for (const auto v : values)
            bytes.insert(bytes.end(), gridPaletteSize, static_cast<std::uint8_t>(v));
        return bytes;
    };
    const auto grid = palettes({10, 100});
    auto palette = palettes({12, 200, 12});
    w2b::util::Json placements{{"models", {{{"colorsIndex", 2}}, {{"colorsIndex", 3}}, {{"colorsIndex", 4}}, {{"colorsIndex", 1}}}}};
    auto room = palette;
    auto same = placements;
    CHECK(w2b::world::SharePalettes(grid, room, same, 5) == 0);
    CHECK(same == placements);
    // one free index: the two equal palettes take the closest grid entry, the far one keeps its own
    CHECK(w2b::world::SharePalettes(grid, palette, placements, 3) == 2);
    CHECK(palette == palettes({200}));
    CHECK(placements["models"] == w2b::util::Json::array({{{"colorsIndex", 0}}, {{"colorsIndex", 2}}, {{"colorsIndex", 0}}, {{"colorsIndex", 1}}}));
}

TEST_CASE("Compiled HUD expressions become RPN")
{
    using w2b::pipeline::HudExpression;
    const auto parse = [](const char* text) { return HudExpression(w2b::util::Json::parse(text)); };
    // the compiler leaves its outer parenthesis open: ( ( -70 - 50 )
    CHECK(parse(R"([{"op":16},{"op":16},{"op":6},{"int":70},{"op":6},{"int":50},{"op":1}])") == "n:70 op:neg n:50 op:-");
    CHECK(parse(R"([{"op":16},{"op":28},{"string":"a b"},{"op":1},{"op":11},{"int":1}])") == "s:a%20b f:dvarint:1 n:1 op:>=");
    // "[" + keybinding( "+actionslot 1" ) + "]"
    CHECK(parse(R"([{"op":16},{"string":"["},{"op":5},{"op":75},{"string":"+actionslot 1"},{"op":1},{"op":5},{"string":"]"}])") ==
          "s:%5b s:%2bactionslot%201 f:keybinding:1 op:+ s:%5d op:+");
    // !ui_active() && a == 0 || b
    CHECK(parse(R"([{"op":16},{"op":7},{"op":33},{"op":1},{"op":14},{"int":2},{"op":12},{"int":0},{"op":15},{"int":3}])") ==
          "f:ui_active:0 op:! n:2 n:0 op:== op:&& n:3 op:||");
    CHECK_THROWS(parse(R"([{"op":16},{"op":12},{"int":0}])"));
    CHECK(w2b::pipeline::HudFontRole(6, 0.3) == "objective");
    CHECK(w2b::pipeline::HudFontRole(4, 0.548) == "bold");
    CHECK(w2b::pipeline::HudFontRole(0, 0.381) == "extrabig");
}

TEST_CASE("Sounds decode as XAudio2 2.0 plays them")
{
    using namespace w2b;
    const auto bytes = [](const std::initializer_list<int> values) { std::string out; for (const int value : values) out += static_cast<char>(value); return out; };
    const auto put = [](std::string& out, const auto value) { out.append(reinterpret_cast<const char*>(&value), sizeof(value)); };
    const auto chunk = [&](const char* tag, const std::string& body)
    {
        std::string out = tag;
        put(out, static_cast<uint32_t>(body.size()));
        out += body;
        if (body.size() & 1)
            out += bytes({0x00});
        return out;
    };
    const auto wave = [&](const uint16_t tag, const uint16_t channels, const uint16_t bits, const std::string& rest)
    {
        std::string fmt;
        put(fmt, tag);
        put(fmt, channels);
        put(fmt, uint32_t{48000});
        put(fmt, static_cast<uint32_t>(48000 * channels * bits / 8));
        put(fmt, static_cast<uint16_t>(channels * bits / 8));
        put(fmt, bits);
        const auto body = "WAVE" + chunk("fmt ", fmt) + rest;
        std::string out = "RIFF";
        put(out, static_cast<uint32_t>(body.size()));
        return out + body;
    };
    const auto folder = std::filesystem::temp_directory_path() / "w2b_sound_test";
    const auto decode = [&](const std::string& bytes)
    {
        const auto path = folder / "sound.wav";
        files::WriteBytes(path, bytes);
        const auto wav = audio::Convert(path, {}).first;
        REQUIRE(wav);
        const auto pcm = *audio::ParseChunks(*wav).Find("data");
        std::vector<int16_t> out(pcm.size() / 2);
        std::memcpy(out.data(), pcm.data(), out.size() * 2);
        return out;
    };
    using Samples = std::vector<int16_t>;
    CHECK(decode(wave(1, 1, 8, chunk("data", bytes({0x80, 0x00, 0xFF, 0x81})))) == Samples{0, -32768, 32512, 256});
    CHECK(decode(wave(1, 1, 24, chunk("data", bytes({0x00, 0x01, 0x00, 0x00, 0x00, 0x80})))) == Samples{1, -32768});
    CHECK(decode(wave(1, 1, 32, chunk("data", bytes({0x00, 0x00, 0x02, 0x00})))) == Samples{2});
    std::string floats;
    for (const float value : {0.5f, -2.0f, 1.0f})
        put(floats, value);
    CHECK(decode(wave(3, 1, 32, chunk("data", floats))) == Samples{16384, -32768, 32767});
    // a partial frame is dropped; nothing after data counts, nor what comes before in it twice
    CHECK(decode(wave(1, 2, 16, chunk("PRIV", "a") + chunk("PRIV", "b") + chunk("smpl", "c") + chunk("data", bytes({0x01, 0x00, 0x02, 0x00, 0x03, 0x00})) + "cue"))
          == Samples{1, 2});
    CHECK(decode(wave(1, 1, 16, chunk("data", bytes({0x07, 0x00}))) + bytes({0xFF, 0xFF, 0xFF, 0xFF, 0xFF})) == Samples{7});
    auto cut = wave(1, 1, 16, chunk("data", bytes({0x07, 0x00, 0x08, 0x00})));
    cut.resize(cut.size() - 2);
    files::WriteBytes(folder / "sound.wav", cut);
    CHECK_THROWS_AS(audio::Convert(folder / "sound.wav", {}), audio::SoundError);
    std::filesystem::remove_all(folder);
}

TEST_CASE("WaW's impact table becomes BO2's rows and surfaces")
{
    using namespace w2b;
    std::vector<std::vector<std::string>> rows(16, std::vector<std::string>(35));
    rows[0][13] = "impacts/metal"; // bullet_small_normal on metal
    rows[0][31] = "impacts/blood"; // body nonfatal
    rows[9][5] = "impacts/lost";   // grenade_bounce on concrete
    rows[14][0] = "maps/tesla";    // tank_shell, default surface
    const auto t6 = pipeline::T6Impacts(rows, {{"impacts/metal", "waw/m"}, {"impacts/blood", "waw/b"}, {"maps/tesla", "waw/t"}});
    REQUIRE(t6.size() == 21);
    for (const auto& row : t6)
        CHECK(row.size() == 36);
    CHECK(t6[0][13] == "waw/m");
    CHECK(t6[0][32] == "waw/b"); // after riotshield
    CHECK(t6[0][31].empty());
    CHECK(t6[17][0] == "waw/t");
    CHECK(t6[11][5].empty()); // grenade_bounce: not converted
    CHECK(t6[20][13] == "waw/m"); // blade, a hit WaW lacks
    CHECK_THROWS(pipeline::T6Impacts({}, {}));
}

TEST_CASE("A map's script menu runs its compiled scripts and keys")
{
    using namespace w2b;
    using util::Json;
    const Json window{{"name", "title"},
                      {"rect", {{"x", 85.0}, {"y", 320.0}, {"w", 100.0}, {"h", 32.0}, {"horzAlign", 0}, {"vertAlign", 0}}},
                      {"style", 1},
                      {"border", 0},
                      {"borderSize", 0.0},
                      {"ownerDraw", 0},
                      {"staticFlags", 0x100000},
                      {"dynamicFlags", 0x10004},
                      {"foreColor", {1.0, 1.0, 1.0, 1.0}},
                      {"backColor", {0.0, 0.0, 0.0, 0.5}},
                      {"borderColor", {0.0, 0.0, 0.0, 0.0}},
                      {"background", ",white"}};
    Json item{{"window", window},   {"type", 0},           {"font", 1},           {"textAlignMode", 1}, {"textAlignX", 0.0},   {"textAlignY", 0.0},
              {"textScale", 0.24},  {"textStyle", 0},      {"text", "Select Song"}, {"action", nullptr}, {"onFocus", nullptr},  {"leaveFocus", nullptr},
              {"mouseEnter", nullptr}, {"mouseExit", nullptr}, {"onKey", Json::array()}, {"visibleExp", nullptr}, {"textExp", nullptr},
              {"materialExp", nullptr}, {"rectXExp", nullptr}, {"rectYExp", nullptr}, {"rectWExp", nullptr}, {"rectHExp", nullptr}, {"forecolorAExp", nullptr}};
    auto hidden = item;
    hidden["window"]["dynamicFlags"] = 0;
    hidden["window"]["staticFlags"] = 0;
    const Json menu{{"window", window},
                    {"fullScreen", 0},
                    {"visibleExp", nullptr},
                    {"onOpen", "\"setDvar\" \"cl_bypassMouseInput\" 1 "},
                    {"onClose", nullptr},
                    {"onESC", "\"scriptMenuResponse\" 9 ; \"close\" \"tom\" "},
                    {"onKey", {{{"key", 49}, {"action", "\"scriptMenuResponse\" 1 ; \"close\" \"tom\" "}}}},
                    {"blurRadius", 0.0},
                    {"focusColor", {1.0, 1.0, 1.0, 1.0}},
                    {"items", {item, hidden}}};
    const auto project = std::filesystem::temp_directory_path() / ("w2b-script-menu-" + std::to_string(std::random_device{}()));
    const auto staged = pipeline::StageWawMenus(project, {}, "test", {{"tom", pipeline::CompiledMenuSource("tom", menu)}});
    // no Mod Tools sources: the pause menu stays BO2's, the map's menu converts
    REQUIRE(staged.error);
    REQUIRE(!staged.result.is_null());
    CHECK(staged.result["script_menus"] == Json::array({"tom"}));
    const auto table = files::ReadText(project / "zm/waw_menus.csv");
    CHECK(table.find("scriptmenus,tom") != std::string::npos);
    CHECK(table.find("scriptMenuResponse 9;close tom") != std::string::npos);
    CHECK(table.find("49=scriptMenuResponse 1;close tom") != std::string::npos);
    CHECK(table.find("setDvar cl_bypassMouseInput 1") != std::string::npos);
    CHECK(table.find("item:tom:1,85 320 100 32 0 0,1,white,1 1 1 1,0 0 0 0.5") != std::string::npos);
    CHECK(table.find("Select Song") != std::string::npos);
    CHECK(table.find("n:1") != std::string::npos);
    CHECK(table.find("n:0") != std::string::npos); // the item without "visible 1"
    std::filesystem::remove_all(project);

    // a bank menu opens its pages from an item action and a key handler
    auto bank = menu;
    bank["items"][0]["action"] = "\"open\" \"bank_deposit\" ";
    bank["onKey"] = Json::array({{{"key", 119}, {"action", "\"open\" \"bank_withdraw\" "}}});
    CHECK(pipeline::MenuReferences(pipeline::CompiledMenuSource("bank", bank)) == std::set<std::string>{"bank_deposit", "bank_withdraw"});

    // T6 string tables know no CSV quoting: a comma in an item's text is escaped, not quoted
    bank["items"][0]["text"] = "Press 'Deposit' to add points, or 'Withdraw' (100%)";
    // T4 reads each command's own arguments: no ";" is needed between them
    bank["onESC"] = "\"scriptMenuResponse\" \"esc\" \"close\" self ";
    const auto banked = pipeline::StageWawMenus(project, {}, "test", {{"bank", pipeline::CompiledMenuSource("bank", bank)}});
    REQUIRE(!banked.result.is_null());
    const auto bankTable = files::ReadText(project / "zm/waw_menus.csv");
    CHECK(bankTable.find("Press 'Deposit' to add points%2C or 'Withdraw' (100%25)") != std::string::npos);
    CHECK(bankTable.find('"') == std::string::npos);
    CHECK(bankTable.find("scriptMenuResponse esc;close self") != std::string::npos);
    std::filesystem::remove_all(project);

    // a raw/ui another mod edited that does not parse: the pause menu stays BO2's, the map's menus still convert
    const auto raw = project.string() + "-raw";
    std::filesystem::create_directories(std::filesystem::path(raw) / "ui");
    files::WriteText(std::filesystem::path(raw) / "ui/ingame.txt", "{\n    loadMenu { \"ui/broken.menu\" }\n}\n");
    files::WriteText(std::filesystem::path(raw) / "ui/hud.txt", "{\n}\n");
    files::WriteText(std::filesystem::path(raw) / "ui/broken.menu", "#define F(a) a\nF(1\n");
    const auto broken = pipeline::StageWawMenus(project, {raw}, "test", {{"tom", pipeline::CompiledMenuSource("tom", menu)}});
    REQUIRE(broken.error);
    CHECK(broken.error->find("not found") == std::string::npos); // the sources were found and failed to parse
    REQUIRE(!broken.result.is_null());
    CHECK(broken.result["script_menus"] == Json::array({"tom"}));
    std::filesystem::remove_all(project);
    std::filesystem::remove_all(raw);

    // UGX's objective_info.menu: "exp forecolor A(x)" then "text" on the next line; the text is the item's, not the expression's
    const std::string pause = "{\n    menuDef\n    {\n        name \"pausedmenu\"\n        rect 0 0 640 480\n        itemDef\n        {\n"
                              "            name \"kills\"\n            rect 0 0 100 20\n            exp forecolor A(1 - 0.5)\n"
                              "            text \"Elemental Kills:\"\n            visible 1\n        }\n";
    std::filesystem::create_directories(std::filesystem::path(raw) / "ui");
    files::WriteText(std::filesystem::path(raw) / "ui/ingame.txt", "{\n    loadMenu { \"ui/pause.menu\" }\n}\n");
    files::WriteText(std::filesystem::path(raw) / "ui/hud.txt", "{\n}\n");
    files::WriteText(std::filesystem::path(raw) / "ui/pause.menu", pause + "    }\n}\n");
    const auto ugx = pipeline::StageWawMenus(project, {raw}, "test", {{"tom", pipeline::CompiledMenuSource("tom", menu)}});
    CHECK(!ugx.error);
    REQUIRE(!ugx.result.is_null());
    CHECK(files::ReadText(project / "zm/waw_menus.csv").find("Elemental Kills:") != std::string::npos);
    std::filesystem::remove_all(project);

    // a pause menu that parses and still does not translate leaves the map's script menus standing
    files::WriteText(std::filesystem::path(raw) / "ui/pause.menu",
                     pause + "        itemDef\n        {\n            name \"bad\"\n            forecolor one 1 1 1\n        }\n    }\n}\n");
    const auto untranslated = pipeline::StageWawMenus(project, {raw}, "test", {{"tom", pipeline::CompiledMenuSource("tom", menu)}});
    REQUIRE(untranslated.error);
    REQUIRE(!untranslated.result.is_null());
    CHECK(untranslated.result["script_menus"] == Json::array({"tom"}));
    CHECK(untranslated.result["menus"] == Json::array({"tom"}));
    std::filesystem::remove_all(project);
    std::filesystem::remove_all(raw);

    // WaW opens only precached script menus: a precached name counts when openMenu's argument is built at run time
    const auto scripts = project / "maps/mp/waw";
    std::filesystem::create_directories(scripts);
    files::WriteText(scripts / "bank.gsc", "init()\n{\n    precacheMenu( \"Trem_Bank_Mouse\" );\n    game[\"music\"] = \"tom\";\n    PrecacheMenu( game[\"music\"] );\n}\n"
                                           "use( player )\n{\n    player openMenu( \"trem_bank_\" + level.bank[\"menu_type\"] );\n}\n");
    CHECK(pipeline::ScriptOpenedMenus(project) == std::set<std::string>{"trem_bank_mouse", "tom"});
    std::filesystem::remove_all(project);
}

TEST_CASE("an empty WaW dynent constraint slot becomes T6's 511, never an index", "[physics]")
{
    using namespace w2b;
    using Json = util::Json;
    const auto project = std::filesystem::temp_directory_path() / ("w2b-dynents-" + std::to_string(std::random_device{}()));
    const Json entry{{"xModel", "clutter_peleliu_bucket"}, {"type", 1}, {"flags", 512}, {"physConstraints", {255, 3, 255, 255}},
                     {"destroyFx", nullptr}, {"quat", {0, 0, 0, 1}}, {"origin", {0, 0, 0}}, {"physPreset", nullptr},
                     {"health", 0}, {"contents", 1}, {"targetname", ""}};
    physics::WriteDynents(project, Json::array({entry}), Json::object(), "");
    const auto written = Json::parse(files::ReadText(project / "BSP/dynents.json"));
    // T6 walks a dynent's slots until 511; -1 indexed the constraint table and crashed on an explosion
    CHECK(written["dynents"][0]["physConstraints"] == Json::array({511, 3, 511, 511}));
    std::filesystem::remove_all(project);
}

TEST_CASE("an uncompressed 32-bit map IWD image reads as RGBA", "[textures]")
{
    // IWi 6, format 1 (A8R8G8B8: B, G, R, A in memory), no mipmaps, 1x1
    std::string blob("IWi\x06\x01\x02", 6);
    blob += std::string("\x01\x00\x01\x00\x01\x00", 6);
    blob.resize(28, '\0');
    blob += std::string("\x30\x20\x10\x40", 4);
    const auto dds = w2b::textures::CompressedIwi6ToDds(blob);
    REQUIRE(dds);
    const auto image = w2b::textures::ReadDds(*dds);
    CHECK(image.format == w2b::textures::Format::rgba);
    CHECK(image.ConvertPixels(image.payload) == std::string("\x10\x20\x30\x40", 4));
}

TEST_CASE("Rumble notes T4 never played become plain notes in staged xanims", "[pipeline]")
{
    namespace fs = std::filesystem;
    struct Fixture
    {
        fs::path root = fs::temp_directory_path() / ("w2b-rumble-notes-" + std::to_string(std::random_device{}()));
        bool created = fs::create_directory(root);
        ~Fixture()
        {
            if (created)
            {
                std::error_code error;
                fs::remove_all(root, error);
            }
        }
    } fixture;
    REQUIRE(fixture.created);
    // raw v17, 2 frames, no bones, no delta: the note section starts at byte 10
    const std::string header("\x11\x00\x02\x00\x00\x00\x00\x00\x00\x00", 10);
    const auto note = [](const std::string& name, const uint16_t frame)
    { return name + std::string(1, '\0') + static_cast<char>(frame & 0xff) + static_cast<char>(frame >> 8); };
    const auto animation = [&](const std::vector<std::pair<std::string, uint16_t>>& notes)
    {
        std::string raw = header + static_cast<char>(notes.size());
        for (const auto& [name, frame] : notes)
            raw += note(name, frame);
        return raw;
    };
    const auto& project = fixture.root;
    const auto reload = animation({{"sndnt#fly_mag_out", 3}, {"rmbnt#reload_clipout", 4}, {"rmbnt#reload_rechamber", 300}, {"end", 1}});
    const auto raise = animation({{"rmbnt#reload_rechamber", 2}});
    const auto plain = animation({{"sndnt#fly_mag_out", 3}, {"end", 1}});
    // weapon animations stage under content_source/xanim, the map zone's under xanim
    w2b::files::WriteBytes(project / "content_source/xanim/waw_xanim/viewmodel_reload", reload);
    w2b::files::WriteBytes(project / "content_source/xanim/waw_xanim/viewmodel_idle", plain);
    w2b::files::WriteBytes(project / "xanim/actor_raise", raise);

    const auto ignored = IgnoreRumbleNotes(project);

    REQUIRE(ignored.size() == 3);
    CHECK(ignored[0].animation == "xanim/actor_raise");
    CHECK(ignored[0].renamed == "rmbnt_reload_rechamber");
    CHECK(ignored[0].frame == 2);
    CHECK(ignored[1].animation == "content_source/xanim/waw_xanim/viewmodel_reload");
    CHECK(ignored[1].note == "rmbnt#reload_clipout");
    CHECK(ignored[1].renamed == "rmbnt_reload_clipout");
    CHECK(ignored[1].frame == 4);
    CHECK(ignored[2].renamed == "rmbnt_reload_rechamber");
    CHECK(ignored[2].frame == 300);
    // only the names change: size, note count, order and frames stay
    std::string staged;
    REQUIRE(w2b::files::ReadBytes(project / "content_source/xanim/waw_xanim/viewmodel_reload", staged));
    CHECK(staged == animation({{"sndnt#fly_mag_out", 3}, {"rmbnt_reload_clipout", 4}, {"rmbnt_reload_rechamber", 300}, {"end", 1}}));
    std::string untouched;
    REQUIRE(w2b::files::ReadBytes(project / "content_source/xanim/waw_xanim/viewmodel_idle", untouched));
    CHECK(untouched == plain);
    CHECK(IgnoreRumbleNotes(project).empty());

    // a rumble note outside a readable note section is reported, not skipped
    w2b::files::WriteBytes(project / "xanim/broken", reload + "x");
    CHECK_THROWS_AS(IgnoreRumbleNotes(project), std::invalid_argument);
}

TEST_CASE("retained BO2 weapons register the rumbles their notes and explosions play", "[pipeline]")
{
    // T6 plays a rumble only by a precached name (t6zm.exe sub_7BA580 -> sub_5F41C0); weapon
    // registration registers fireRumble, meleeImpactRumble and reloadRumble itself (0x548D1D..0x548D4D)
    namespace fs = std::filesystem;
    struct Fixture
    {
        fs::path root = fs::temp_directory_path() / ("w2b-rumble-registration-" + std::to_string(std::random_device{}()));
        bool created = fs::create_directory(root);
        ~Fixture()
        {
            if (created)
            {
                std::error_code error;
                fs::remove_all(root, error);
            }
        }
    } fixture;
    REQUIRE(fixture.created);
    const auto project = fixture.root / "project";
    const auto raw = fixture.root / "raw";
    // a BO2 raw v19 xanim: the notes are NUL-terminated names wherever the section starts
    const auto xanim = [](const std::vector<std::string>& notes)
    {
        std::string raw("\x13\x00\x05\x00", 4);
        for (const auto& name : notes)
            raw += name + std::string("\0\x01\0", 3);
        return raw;
    };
    w2b::files::WriteBytes(raw / "xanim/viewmodel_throw", xanim({"rmbnt#reload_small", "end"}));
    w2b::files::WriteBytes(raw / "xanim/viewmodel_pullpin", xanim({"rmbnt#reload_small"}));
    w2b::files::WriteBytes(raw / "xanim/viewmodel_idle", xanim({"end"}));
    w2b::files::WriteText(raw / "weapons/mp/frag_zm",
                          "WEAPONFILE\\idleAnim\\viewmodel_idle\\fireAnim\\viewmodel_throw\\holdFireAnim\\viewmodel_pullpin\\explosionRumble\\grenade_rumble\\fireRumble\\");
    w2b::files::WriteText(raw / "weapons/mp/pistol_zm", "WEAPONFILE\\idleAnim\\viewmodel_idle\\fireRumble\\pistol_fire\\meleeImpactRumble\\defaultweapon_melee");
    // the map's own registrations and converted weapons share the slots
    w2b::files::WriteText(project / "maps/mp/waw/_load.gsc", "main()\n{\n    precacherumble( \"damage_heavy\" );\n}\n");
    w2b::files::WriteText(project / "content_source/weapons.runtime.json", "{\"weapons\": [\"waw_gun\"]}");
    w2b::files::WriteText(project / "content_source/weapons/waw_gun", "WEAPONFILE\\fireRumble\\smg_fire\\reloadRumble\\reload_large");

    const auto registration = NativeWeaponRumbles(project, raw, {"mp/frag_zm", "mp/pistol_zm"});

    CHECK(registration.Names() == std::set<std::string>{"grenade_rumble", "reload_small"});
    REQUIRE(registration.rumbles.size() == 3);
    CHECK(registration.rumbles[0].weapon == "mp/frag_zm");
    CHECK(registration.rumbles[0].source == "explosionRumble");
    CHECK(registration.rumbles[1].source == "xanim viewmodel_pullpin");
    CHECK(registration.rumbles[2].source == "xanim viewmodel_throw");
    CHECK(registration.registered == std::set<std::string>{"damage_heavy", "defaultweapon_melee", "grenade_rumble", "pistol_fire", "reload_large",
                                                           "reload_small", "smg_fire"});
    const auto source = RumbleRegistrationSource(registration.Names());
    CHECK(source.find("    precacherumble( \"grenade_rumble\" );\n    precacherumble( \"reload_small\" );\n") != std::string::npos);
    // the level script registers them before anything else can wait
    const auto entry = w2b::gsc::port::LevelEntrySource("nazi_zombie_test");
    CHECK(entry.find("_waw2bo2_rumbles::init();") < entry.find("_waw2bo2_compat::init();"));

    // the zone may name another weapons folder than the definition's
    CHECK(NativeWeaponRumbles(project, raw, {"sp/frag_zm"}).Names() == std::set<std::string>{"grenade_rumble", "reload_small"});
    // a retained weapon without its raw definition is reported, not skipped
    CHECK_THROWS(NativeWeaponRumbles(project, raw, {"mp/missing_zm"}));
}

TEST_CASE("staged scripts only name animations their animtree declares", "[pipeline]")
{
    // T6 refuses the server script load on the first %animation its #using_animtree lacks
    // ("animation 'x' not defined in anim tree 'player'"); the check lists every one at once.
    namespace fs = std::filesystem;
    struct Fixture
    {
        fs::path root = fs::temp_directory_path() / ("w2b-animtree-check-" + std::to_string(std::random_device{}()));
        bool created = fs::create_directory(root);
        ~Fixture()
        {
            if (created)
            {
                std::error_code error;
                fs::remove_all(root, error);
            }
        }
    } fixture;
    const auto project = fixture.root / "project", bo2Raw = fixture.root / "raw";
    fs::create_directories(project / "animtrees");
    fs::create_directories(project / "maps/mp/waw");
    fs::create_directories(bo2Raw / "animtrees");
    w2b::files::WriteText(project / "animtrees/player.atr", "// header\nroot\n{\n\tint_attack_intro // note\n}\n");
    w2b::files::WriteText(bo2Raw / "animtrees/zm_generic.atr", "zombie_walk\n");
    w2b::files::WriteText(project / "maps/mp/waw/banzai.gsc",
                     "#using_animtree( \"player\" );\nf()\n{\n\ta = %int_attack_intro;\n\tb = %int_attack_success;\n\tc = 7 % d;\n}\n"
                     "#using_animtree( \"zm_generic\" );\ng()\n{\n\ta = %zombie_walk;\n\tb = %zombie_run;\n\tc = %root;\n}\n"
                     "#using_animtree( \"missing_tree\" );\nh()\n{\n\ta = %x;\n}\n");
    CHECK(w2b::pipeline::TreeNames("// a b\nbody\n{\n\tClip_A // c\n}\n") == std::set<std::string, std::less<>>{"root", "body", "clip_a"});
    CHECK(w2b::pipeline::CheckAnimationTrees(project, bo2Raw)
          == std::vector<std::string>{"maps/mp/waw/banzai.gsc:5: animation 'int_attack_success' not defined in anim tree 'player'",
                                      "maps/mp/waw/banzai.gsc:12: animation 'zombie_run' not defined in anim tree 'zm_generic'",
                                      "maps/mp/waw/banzai.gsc:18: animation 'x': anim tree 'missing_tree' is in neither the map nor BO2"});
}

TEST_CASE("the whole-map level script hands T6's actor callbacks to compat before the map runs", "[pipeline]")
{
    // T6 applies an actor's damage only through CodeCallback_ActorDamage -> finishactordamage
    // (t6zm sub_4A43F0); the gametype's main set BO2's callbacks before the level's main.
    const auto source = w2b::gsc::port::LevelEntrySource("nazi_zombie_test");
    const auto init = source.find("_waw2bo2_compat::init();");
    const auto callbacks = source.find("_waw2bo2_compat::waw_engine_callbacks();");
    const auto main = source.find("nazi_zombie_test::main();");
    REQUIRE(init != std::string::npos);
    REQUIRE(callbacks != std::string::npos);
    REQUIRE(main != std::string::npos);
    CHECK(init < callbacks);
    CHECK(callbacks < main);
}
