# Plan: run the map's code as a whole

Branch: `refactor/run-whole-map`. Goal: a converted map starts the way it does in WaW. Its level
script `main()` runs from the top through the translation layer, and every call it makes runs
the map's code. BO2 is reduced to the engine glue T6 calls. `CLAUDE.md` section 1 describes the
mechanism this replaces; it is updated when this lands.

## What the port does today (measured from the code)

The boundary is `IsCore` (`native/src/gsc/port/sources.cpp`): a script is "core" when it is in
`gsc_api.json` `core_scripts`, `template_scripts`, or matches `core_patterns` (`^maps\_zombiemode`,
`^maps\_callback`, `^animscripts\`) and is stock. `preserved_scripts` are exempt.

- **Non-core scripts are already ported whole.** `PortMapImpl` (`portmap.cpp`) queues the map's
  main and every script it reaches; each is translated (`Translator::Translate`) into its own
  namespace, `maps\mp\waw\<path>`, so nothing collides with BO2's scripts.
- **Core scripts are not ported.** A call into one resolves to its BO2 counterpart from
  `core_scripts` (`maps\_zombiemode` -> `maps\mp\zombies\_zm`, `maps\_load` ->
  `maps\mp\zombies\_load`, `maps\_callbackglobal` -> none, ...). Where the map needs one of
  their functions, it is extracted piecemeal into the generated `_waw2bo2_core.gsc`:
  `ExtractEntry`, `ExtractLevelState`, `ExtractMainLevelState`, `ExtractRoundLoop`,
  `ExtractRoundHealth`, `ExtractRoundCounter`, `ExtractSourcePlayerDamage`,
  `ExtractDamagePrelude`, `ExtractCustomIntermission`, `ExtractEndGame`
  (`translator_extract.cpp`), collected into `framework_level_state()`.
- **The zombie AI runs on a native runtime** (`zombiebehavior.cpp`, generated
  `_waw2bo2_zombie_behavior.gsc`) that feeds the map's speed, selection, chase, respawn and
  last-zombie rules into BO2's round spawning.
- **BO2's template main hosts the map:** `HookBo2Main`, `SplitMain`, `FrameworkHooks`,
  `LoadHooks`, the `replacefunc` native replacements, and the per-system hooks listed in
  `CLAUDE.md` section 1 and `portmap.cpp` (`ExplodersHook`, `JuggernogHooks`, `AnnouncerHook`,
  `PowerupModelsHook`, `SoundTableHook`, `ZombieVocalsHook`, `QuoteHooks`, `SkillSignalsHook`),
  plus the template edits in `generators.cpp` (`HookBo2Box`, `HookBo2Weapons`,
  `HookBo2Characters`, `HookBo2ClientCharacters`, `HookBo2Animtrees`, `HookBo2PerkServer`,
  `HookBo2PerkClient`) and `player_loadout_glue`.

So "port the framework whole" mostly means **moving scripts across the `IsCore` boundary**: the
translation machinery that ports `_zombiemode_perks` whole today ports `_zombiemode` and `_load`
the same way. The work is in what T6 needs once BO2's `_zm` no longer runs.

## Where WaW and T6 meet: the engine callbacks

Both engines start a level the same way: the engine calls `CodeCallback_*` functions, which
dispatch through `level.callback*` pointers.

| | WaW (`raw/maps`) | T6 (`raw/maps/mp/gametypes_zm`) |
| --- | --- | --- |
| Engine entry | `_callbacksetup::CodeCallback_StartGameType`, `_PlayerConnect`, `_PlayerDamage`, `_PlayerKilled`, `_PlayerLastStand`, `_PlayerRevive`, `_SaveRestored`, `_LevelNotify` | `_callbacksetup::codecallback_startgametype`, `_playerconnect`, `_playerdamage`, `_playerkilled`, `_playerlaststand`, `_playermelee`, `_actordamage`, `_actorkilled`, host migration, menu response |
| Who sets `level.callback*` | the map: `level thread maps\_callbacksetup::SetupCallbacks()` (Der Riese `main()`), pointing at `maps\_callbackglobal` | `_callbacksetup::setdefaultcallbacks` -> `_globallogic*`, then the gametype (`zclassic::main` -> `_zm_gametype::main`) |
| Player spawn | `_callbackglobal::Callback_PlayerConnect` -> `spawnPlayer` | `_globallogic_player` / `_globallogic_spawn` -> `_zm_gametype` |

That is the natural glue line: **T6's `codecallback_*` stay (the engine calls them by name); the
`level.callback*` they dispatch to become the map's ported `_callbackglobal` functions**, set by
the map's own `SetupCallbacks()` call. Each difference in what the T6 engine passes or expects
(argument lists differ: T6 adds `boneindex`, `playermelee`, actor callbacks) is adapted in
compat, as engine semantics.

## Target boundary

Ported whole, run from their call sites (in the map's namespace):

- the map's level script and everything it reaches;
- `maps\_load`, `maps\_callbacksetup`, `maps\_callbackglobal`, `maps\_zombiemode` and every
  `maps\_zombiemode_*`, `maps\_laststand`, `maps\_gameskill`, `maps\_loadout`, `maps\_utility`,
  `maps\_utility_code`, `common_scripts\utility`, `maps\_hud_util`, `maps\_fx`, `maps\_createfx`,
  `maps\_art`, `maps\_music`, `maps\_audio`, `maps\_ambientpackage`, `maps\_introscreen`,
  `maps\_spawner`, and the rest of the SP framework the map reaches.

**The strict minimum of BO2** (the user's requirement, 2026-12-09): nothing of BO2 runs
first with the map injected into it. BO2 script stays only where the T6 engine calls it or
cannot work without it, and each piece is justified by an engine read or a T6 error, not by
"BO2 did it". Engine glue (listed with its reason in `gsc_api.json`):

- the entry points T6 resolves by name (`sub_52A1C0`): `maps/mp/gametypes_zm/<g_gametype>::main`
  and the `CodeCallback_*` functions in `maps/mp/gametypes_zm/_callbacksetup`. These do not have
  to be BO2's: the mod can ship its own minimal gametype and `_callbacksetup` that only do what
  the engine needs and dispatch to the map's `level.callback*`. BO2's `_zm_gametype`,
  `_globallogic*` and `_zm` do not run unless a measured engine requirement needs one of their
  functions, and then only that function;
- actor creation and AI animation: `animscripts\` stay T6 ASD (WaW animscripts drive T4's
  animation system, which T6 does not have); the map's AI think/damage/death scripts run on top;
- LUI/HUD and the clientfields the client scripts and LUI read;
- windows: BO2 zbarriers (the approved exception, unchanged).

## Questions to answer with evidence before cutting

1. **Startup order.** When does T6 call the level script `main()` relative to the gametype's
   `main()` and `codecallback_startgametype`? WaW calls `main()` first and the map wires its
   callbacks there. Read `t6zm.exe` (IDA, `int_convert` for every conversion) and
   `_callbacksetup`/`_zm_gametype`.
2. **What the T6 engine requires of a zombies level** with no `_zm::init`: `g_gametype`,
   session state, spawn points, the dvars and clientfields LUI reads, `level.zombiemode`.
   Find each by its failure (T6 error or engine read), not by name.
3. **SP builtins T6 lacks** that `_load`/`_callbackglobal`/`_zombiemode` call (`SaveGame`,
   `SetAILimit`, `bbPrint`, `DisableGrenadeSuicide`, ...): `gsc-link` over the ported
   framework lists them; each becomes a compat builtin with WaW's semantics or a report.
4. **Which existing hooks encode a real T6 requirement** (keep as glue at the map's call site)
   and which only re-create the map's behaviour around BO2 (delete once the map's code runs):
   one line per hook, with its `git log` reason.
5. **The native zombie runtime** (`zombiebehavior.cpp`): which parts are T6 actor glue (ASD,
   pathing) and which re-implement `_zombiemode_spawner` logic the ported script now runs.

## Steps (each leaves every test map playable)

1. **Measure.** Mark the framework scripts as ported (not core) behind a build option, port the
   corpus with `gsc-port`, and record every `gsc-link` failure and every SP builtin. Answer
   questions 1-2 in IDA. No behaviour change on the default path.
2. **Callbacks and `_load`.** The map's `SetupCallbacks()`/`_callbackglobal` own the callbacks
   behind T6's `codecallback_*`; `_load::main` runs whole. Remove `LoadHooks` and the BO2
   `_load` mapping.
3. **`_zombiemode::main` whole.** Remove `SplitMain`, `FrameworkHooks`, `framework_level_state`
   and the `Extract*` piecemeal paths, `_zm::init` and the template-main edits; the level script
   is the map's `main()`. Glue for what T6 still needs, at the map's call site.
4. **Native replacements and hooks.** Each `native_replacements` entry and each remaining hook
   is deleted (the map's code runs) or becomes listed glue. Delete `replacefunc`,
   `preserved_template_inits`, `core_scripts` entries that no longer apply.
5. **Clean up.** Dead `gsc_api.json` sections and the code that read them go; paths that carry
   `util::Json` move to typed structs. Update `CLAUDE.md` section 1 and
   `docs/CONVERT_THE_WHOLE_MAP.md`.

Gates per step: `gsc-check`, `gsc-link`, `gsc-port` over the corpus clean; `w2b_tests.exe` and
the lint pass; the test maps (Cheese Cube, Nacht, Verruckt, Shi No Numa, Der Riese, Project X,
one map with its own framework) load and play through the checklist in the assignment.

## Measurements

### T6 startup order (`t6zm.exe`, Steam IDB)

- `sub_52A1C0` resolves the gametype script `maps/mp/gametypes_zm/<g_gametype>::main` (kept in
  `dword_23FD6E0`) and every `CodeCallback_*` in `maps/mp/gametypes_zm/_callbacksetup`
  (`CodeCallback_StartGameType` in `dword_23FD6E4`, ...). A missing one is a load error
  (`sub_6DF0B0( 1, ... )`), except `CodeCallback_GlassSmash` and
  `CodeCallback_PreHostMigrationSave`.
- `sub_846630` resolves the level script `maps/mp/<mapname>`: optional
  `gamemode_callback_setup` (`dword_23FD6C8`) and `main` (`dword_23FD6CC`).
- `sub_63E010` runs them in this order (calls at `0x63E6BE`, `0x63E6C3`, `0x63E6C8`):
  1. `sub_67C150`: the level's `gamemode_callback_setup` if it has one, then the gametype's
     `main`;
  2. `sub_43D2E0`: the level script's `main` (then two more handles, `dword_23FD6D8` and
     `dword_23FD6DC`, not identified yet);
  3. `sub_4365E0`: `CodeCallback_StartGameType`.

### Porting the framework whole (offline, `gsc-port --whole-map`)

- Only marking the framework scripts "preserved" in `gsc_api.json` fails on every map: the
  piecemeal extractor still cuts functions out of `_zombiemode` (`chalk_one_up: unbalanced (`).
  The extraction path has to be bypassed, not re-flagged.
- `PortWholeMapImpl` (`portmap.cpp`) with `Sources::wholeMap` (nothing is core, animscripts
  included: T6 never calls WaW's animscripts, the map's scripts call their helpers such as
  `animscripts\death::do_gib`): all 37 corpus entries port and link with 0 problems, as the
  old path does. Cheese Cube ports 176 scripts: `_load`, `_callbacksetup`, `_callbackglobal`,
  every `_zombiemode*`, `_laststand`, `_gameskill`, `_loadout`, the animscripts helpers.
- WaW builtins T6 lacks become generated stubs (`_waw2bo2_stubs.gsc`, about 120 for Cheese
  Cube: `SaveGame`, `SetAILimit`, `setanimknob*`, `unlink`, `stopsound`, turrets, threat
  bias...). Each needs a decision (no-op with the reason, or a compat builtin with WaW's
  semantics); that list is question 3.
- `level.callback*` keeps its name through the port, so T6's `codecallback_*` reach the map's
  `_callbackglobal`. T6 passes `timeoffset, boneindex` where WaW's `Callback_PlayerDamage`
  names `modelIndex, psOffsetTime`; WaW forwards them to `finishPlayerDamage`, which in T6 takes
  them in T6's order. T6-only callbacks (`playermelee`, `actordamage`, `actorkilled`) still
  dispatch to BO2's `_globallogic` defaults: to check in game.
- `_waw2bo2_compat::init` started bridges that handed the map's state to BO2's framework:
  `power_bridge`, `all_players_connected_bridge` (with `waw_spawnplayer`),
  `first_player_ready_bridge`, the score/stats copy in `waw_player_stats`, the BO2 weapon
  limit and the stock-perk paths. They are gone: the map's own `_load`, `_callbackglobal`,
  `_zombiemode` and power scripts send those signals now. Still to check in game:
  `waw_window_paths`, `waw_zone_bookkeeping`, `waw_window_board_visibility` (zbarrier windows,
  see question 5) and `waw_revive_waypoints`.

### The pipeline in whole-map mode (Cheese Cube)

- **Server level script:** `WriteLevelEntry` writes `maps/mp/<project>.gsc`: `compat::init`,
  the animtrees init, then the map's `main()`. BO2's template server scripts (`_fx`, `_amb`,
  `_classic`, `_gamemodes`, createfx/createart) are no longer staged: T6 resolves only the
  level script's `main` (and `gamemode_callback_setup`) by the map's name (`sub_846630`).
- **Actor glue:** `zombie_spawn_init` / `dog_init` still get T6 actor setup first (gsc_api
  `actor_glue`), now from `_waw2bo2_actor_glue.gsc` (`zombiebehavior::ActorGlueSource`),
  which also holds `waw_scripted_index` for compat's `waw_animscripted`. The native AI runtime
  (`_waw2bo2_zombie_behavior`, the BO2 spawner patches of `StageNativeSupport`) is not staged.
- **Client:** BO2's client `_zm::init` registers BO2's clientfields; with the server no longer
  running BO2's `_zm`, T6 would refuse the map ("Client and server clientfield registrations
  don't match", the reason `IncludeServerPowerups` existed). So the client is whole too:
  `FinishClientScripts` writes `clientscripts/mp/<project>.csc` (compat's client systems, the
  `_amb` declarations, then the map's client main through `_waw2bo2_client::init`), and
  `PortMapClient` (whole mode) ports WaW's `clientscripts\_load`, `_callbacks`, `_fx`,
  `_zombiemode_tesla`... instead of dropping their calls. T6's engine still calls BO2's
  `clientscripts\mp\_callbacks` (engine glue); its connect path runs BO2's `_fx::fx_init`, so
  the glue hands `createfxent` and the light structs to the map at connect and then calls
  WaW's `_callbacks::localclientconnect`, whose `effects_init_<n>` notify starts WaW's
  `_fx::fx_init` from `_load`, as T4's engine did. WaW's sound runtime calls (`_audio`,
  `_ambientpackage`) stay on T6's audio scripts under the sound rules.
- **Client builtins T6 lacks** (`PlayLocalSound`, `setBusVolume`/`GetBusName`, profile and
  achievement calls in `_collectibles`/`_russian_diary`, `loadedfx`) become reported stubs in
  `_waw2bo2_client_stubs.csc`, as on the server. `PlayLocalSound` (last stand heartbeat) and
  the bus calls need compat builtins with WaW's semantics.
- **T4 grammar:** `( expr ).size` / `.field` / `[i]` compile in T4 (`primary` includes a
  parenthesized expression) and not in T6 (WaW's `_debug::debugchains`). `vm_rules`
  `GroupedObject` drops the parentheses around a postfix expression and reads a compound
  expression's size through `waw_size`. Same family: an index on a call's result
  (`GetDvar( ... )[i]`, `_endmission`) becomes `waw_index( call, i )`, and a method called on a
  call's result (`get_players()[0] thread f()`, `_debug`, `_vehicle`) keeps the object in a
  local first (`CalledObject`, statement position only, else reported).
- **Animation references:** `%name` after any operator (`throwAnim == %prone_grenade_a`,
  `animscripts\combat_utility`) is an animation, not modulo (`rewrites::IsAnimationRef`, shared
  by all four readers); missing ones become `undefined`, reported. T6 refuses the whole server
  script load on one undefined anim name.
- **Linker-required scripts:** OAT's `BSPLinker::AddDefaultRequiredAssets` puts
  `maps/mp/<project>_amb.gsc`, `_fx.gsc` and `clientscripts/mp/<project>_fx.csc` in every map
  zone; `WriteLinkerRequiredScripts` writes them empty (the map's own scripts do that work).
- **`fxanim_props` on the server:** BO2's client glue (`clientscripts\mp\zombies\_players::
  on_connect` -> `_fxanim.csc`) declares the tree, and T6 drops the client when the server has
  not ("Couldn't find animtree 'fxanim_props' on the server"). `WriteLevelEntry` always
  registers it in `_waw2bo2_animtrees.gsc`, as stock maps do in their server `_fx`.

## Handoff (2026-12-10, branch `refactor/run-whole-map`)

Test map: Cheese Cube Unlimited (`nazi_zombie_ccube_u`), installed as `zm_ccube_waw`.
84/84 tests pass, lint clean. Commits on the branch since `b1be6e0` (oldest first):

| Commit | Fix |
|---|---|
| `1d7ce3f`, `2684845`, `172296f` | Rename `rmbnt#` notetracks (T4 never played them; T6 drops the client on an unregistered rumble) |
| `932f005` | Stage every animtree the whole-map scripts use; `%root`; build-time check of `%anim` refs |
| `0ebdecd` | Actor damage: compat `level.callbackactordamage` only calls `finishactordamage` (T6 `sub_4A43F0` applies nothing itself) |
| `7c3483f` | Join state T6 needs from script: team allies, sprint time, `class` script menu, `hud_visible` |
| `eb4fe7c` | Keep WaW's `ui_gametype`/`g_gametype` writes away from T6's lobby |
| `8bf7964` | `GetBusCount`/`GetBusName` from WaW's bus table (client) |
| `c862322` | Player damage scaled as T4's `G_Damage` (`t4sp.exe sub_4F5D70`) before WaW's callback |
| `f313b3a` | Zombie melee = actor weapon `meleeDamage` + `rand()%5` (`t4sp.exe sub_54FF60`, `defaultweapon` 150); sprint duration/cooldown |
| `0578d11` | `useAsMelee` on every WaW weapon with its own melee (T6 `sub_5B1670`, `sub_94FAD0`, `sub_94B970`, `sub_5C2B60`) |
| `711c6f8` | Drop the actor glue's damage dispatch: WaW's `_gameskill::auto_adjust_enemy_death_detection` already scores each hit |

Confirmed in game by RedX2 (playtests 1-12): the map loads and rounds run; sound and music;
HUD; pausing; zombies hit and path; 2 zombie hits down the player; sprint; melee; 10 points
per non-lethal hit, kill points. Not fixed: Interact (F) — see below. CZ75 reload sounds are
missing because the map never shipped them (nothing to fix).

### Open: Interact (F) does nothing

No hint appears and no use trigger ever fires: not the map's 69 `trigger_use` (wallbuys,
debris, the kap40 chalk, `handle_pick_trig`) and not a BO2-style `trigger_radius_use` spawned
by script. The use button itself reaches script (`usebuttonpressed()` is 1 on F).

How T6 picks a use target (`t6zm.exe`, Plutonium IDB):

- `sub_56CC30` (per-client frame) calls `sub_6F70E0` (Player_UpdateActivate), which clears
  `ps+1172` (hint type) and sets `ps+1180` (target entity, 1023 = none), `ps+1176` (hint
  string). The press goes `sub_590950` -> `sub_86C2D0` (needs `ps+1172 != 0`, `ps+1180 != 1023`,
  and `sub_408AB0(0)`, the server VM running with no pending error), then `sub_86C660` ->
  `sub_86C3E0` -> `sub_86C220`, which notifies `"trigger"`.
- `sub_6F70E0` gates before looking: gentity health (+424) > 0; gentity +368 == 0 (turret in
  use: `sub_6BA340`, `sub_86C2D0`); `pm_flags` (ps+12) `& 0xC` and `& 0x208000` clear;
  `ps+256 & 0x10000000` and `& 0x10` clear; `ps+16 & 0x200000` clear (set by `sub_94B3D0`
  when the weapon def's +1904 == 6; cleared by `sub_834590`); weaponstate (ps+464) not 22-27;
  not (`ps+112` set or weaponstate 44-46) unless `sub_61D2A0` finds a downed player; `pm_type`
  (ps+4) != 7 (set in `sub_56CC30` when client+22512 is set); `ps+16 & 0x1000000` clear (set
  only by a player-link method, `sub_443FF0`); `ps+1200` (location selector) 0 or low nibble
  0xF; `ps+252 & 0x4000` clear; client+22148 `& 0x1C` clear (4 = freezecontrols, 0x10 =
  freeze-allow-look, 8 = disableusability; script methods at `0x827030`-`0x827243` only).
- `sub_86C750` builds the candidate list: entities with contents (+280) `0x200000` in a box of
  ±384 / ±96 around the eye (`sub_43B030`). `trigger_use_touch`, `trigger_radius`,
  `trigger_box` (`word_24B72C4/CA/CC`, names from the scr_const init `sub_4EC530`) need the
  player's box to touch them; `trigger_radius`/`trigger_box` also need cursorhint (+160) > 0.
  The rest (incl. `trigger_use`, `word_24B72C2`) need the eye within the use radius dvar
  (`dword_23386DC`) of the bounds centre and, for look-at triggers (+573), a dot of 0.76.
  `trigger_radius`, `trigger_box`, `trigger_radius_use` (`word_24B72D0`) are dropped by
  `sub_86C540` when their team byte (+371) differs from the player's team unless
  `triggerignoreteam` (`0x84b7e3`, sets +574) was called. Then every non-touch candidate needs
  a clear mask-17 trace from the eye to its centre (`sub_522200`).
- Per candidate, `sub_6F70E0` case 0 (eType +216 == 0) drops it when: its invisible-to bit
  for this client is set (+188); its team (+371) is set and differs from client+21748;
  perk (+572) != 63 and the player lacks it; owner (+568) is another player; cursorhint (+160)
  is 0. The BSP spawn `sub_837340` sets perk 63, owner 1023, cursorhint 3 (or the KVP).
- WaW does the same: `t4sp.exe sub_561540` uses radius 72 for `trigger_use`, the same 0.76
  look-at dot and the same mask-17 line-of-sight trace. So the rule is not an engine
  difference.

Ruled out with evidence:

- Script-visible player state (playtest 11, `console_zm_session7.log`): on every F press
  frozen, switching, throwing, reloading, meleeing, ladder, mantling, vehicle, remote and
  linked are 0; stance stand, onground 1, sessionstate playing, health 100, team and
  sessionteam allies, laststand undefined, no revivetrigger. No WaW or compat script calls
  `disableusability`, `freezecontrols` or `beginlocationselection`.
- The map's trigger data (`BSP/entities.json`, `submodels.json`): no cursorhint, team or
  spawnflags KVPs; bounds are local to the origin and sane; the player is `istouching` them.
- Line of sight (playtest 12, `console_zm_session8.log`): at the kap40 chalk
  (`waw_weapon_upgrade`, ent 193) the eye was 25-29 units from the trigger with
  `sighttracepassed` 1 and a `bullettrace` fraction 1 (nothing hit), touching 1. Still no hint.
- Flawed test, corrected: the first test trigger (playtests 9-11) was a `trigger_radius_use`
  without `triggerignoreteam`, which `sub_86C540` always drops; it proved nothing. Playtest
  12's test trigger matched BO2 (`triggerignoreteam`, `setvisibletoall`, `HINT_NOICON`,
  `sethintstring`) and still showed no "B2W use test: press F".

So both a BO2-correct script trigger and the map's triggers with a clear line of sight fail:
the gate is player/engine state that script cannot read. Remaining candidates (not readable
from GSC): `pm_flags` 0x4/0x8/0x8000/0x200000, `ps+256` 0x10000000/0x10, `ps+16` 0x200000
(weapon def +1904 == 6, e.g. a WaW weapon field translated to 6 — check the cz75's T6 fields),
`ps+112`, weaponstate 44-46, `pm_type` 7 (client+22512), `ps+1200`, `ps+252` 0x4000, and the
hint-drawing side (LUI). Next steps: read those fields at runtime (a debugger or a Plutonium
plugin reading `ps` of client 0 each frame), or compare against a stock BO2 map with the same
player join path; check which BO2 join step (`_zm` `onplayerconnect`/`spawnplayer`) clears
any of them.

The probe used for playtests 9-12 is kept out of the branch: `D:\B2W\probe_use_f.patch`
(compat `waw_probe_*` threads: per-press state, test trigger, per-trigger traces). Apply with
`git apply` to reproduce; never commit it.

### Still open besides F

- Melee range: both engines read `player_meleeRange/Width/Height` (`player_bayonetRange` for
  bayonets); T6 also has `player_zombieMelee*` (BO2 uses them only in Turned). Which one T6
  applies to this player is unproven.
- Remaining stubs: the `UNSUPPORTED_GSC_API` list in the build log (`getdifficulty`,
  `issaverecentlyloaded`, `iscoopepd`, `createthreatbiasgroup`, ~120 server stubs), the
  `clientscripts/mp/_vehicle.csc`/`_dogs.csc` parse-tree misses, WaW `shock/*.shock` files.
- The anim knob / flagged animation family item from the coordinator's list (details were
  not recorded in this session's notes; check the earlier playtest logs).
- Other maps after Cheese Cube: Nacht, Verruckt, Shi No Numa, Der Riese, Project X, one
  framework map (ZCT/UGX).
- Delete the injection path (`StageZoneMain`, `staging.cpp`, `StageBo2PerkSupport`,
  `EnsureOwnedClientBootstrap`, `HookBo2Main`, `HookBo2Animtrees`, the non-whole
  `PortMapImpl`, `DOG_ACTOR_GLUE`) and move their `gsc_api.json` reads to structs; then update
  CLAUDE.md section 1 and `docs/CONVERT_THE_WHOLE_MAP.md`.
- Docs: `docs/WAW_GAMEPLAY_SEMANTICS.md` line 22's zombie-hit claim predates `f313b3a`.

### Iterating

- Build: `native\build\waw2bo2n.exe build-map --settings-file <ccube settings>` (9-10 min),
  then `native\build\waw2bo2n.exe package <build>\stage zm_ccube_waw --bo2 "<BO2 dir>" --work
  <build>\mod_build` installs.
- Launch (Plutonium): `& "$env:LOCALAPPDATA\Plutonium\bin\plutonium-bootstrapper-win32.exe"
  t6zm "<BO2 dir>" -lan +set fs_game mods/zm_ccube_waw +set logfile 2 +set developer_script 1
  +devmap zm_ccube_waw`.
- Logs: Plutonium overwrites `%LOCALAPPDATA%\Plutonium\storage\t6\mods\zm_ccube_waw\console_zm.log`
  on every launch. Run a small copier that watches it and saves each session as
  `console_zm_sessionN.log` in a dated folder, so a playtest's log survives the next launch.
- Probes go in compat (`src/waw2bo2/compat/_waw2bo2_compat.gsc`) as `waw_probe_*`; build one
  value per `println` (in T6 a string concatenated with `undefined` becomes `undefined`), and
  only call methods listed in `src/waw2bo2/compat/t6_script_api.json`.

## Handoff (2026-12-09)

State: the whole-map Cheese Cube build completes (`build-map` exit 0, all 76 test cases pass)
and is installed as `zm_ccube_waw`. In-game probes so far:

1. Server compile error `animation 'prone_grenade_a' not defined` (fixed, `IsAnimationRef`).
2. The server then ran WaW's `_load` to the end and the player connected; the client dropped
   with `Couldn't find animtree 'fxanim_props' on the server` (fixed, see above). The LUI
   error the menu shows afterwards is only the aftermath of a COM_ERROR: always read
   `%LOCALAPPDATA%\Plutonium\storage\t6\mods\zm_ccube_waw\console_zm.log` (COM_ERROR lines).
3. With `fxanim_props` registered, the player spawned and WaW's `_zombiemode::round_think`
   ran, then stopped: `ClientSysSetState - state index (-1) out of bounds (0 - 8)` from
   `_music::setmusicstate` (`chalk_one_up`). T6 has 9 client systems (`sub_854C00`/`sub_8280D0`
   refuse an index above 8; T4's script cap was 32). WaW's own scripts register 8 (`_load`
   levelNotify + lsm, `_music`, `_busing`, `_ambientpackage` x2, `_zombiemode` zombify,
   `_collectibles`) and compat registered 3, so `musicCmd` got -1. Fixed: compat shares one
   system, `waw2bo2` (`waw_client_state( kind, state, player )` -> "<kind> <state>",
   `compat_state` on the client), and sends the level-wide states again to each spawning
   player, since a system keeps only its last message.
4. With the shared system the round ran (sounds, music) under a loading screen that never
   closed ("Waiting for other players"). WaW's `_load::all_players_connected` sets the dvar
   `all_players_are_connected` "for use by code" (T4's engine ends the loading screen on it);
   T6 registers that dvar but never reads it (`sub_88A0D0` is its only reference) and ends
   the screen on `setinitialplayersconnected()`. Fixed: compat `waw_setdvar` calls it when
   WaW sets the dvar. (The T4 side is from WaW's own comment: `CoDWaW.exe` is packed, so the
   string has no xrefs; confirm in the unpacked `t4sp.exe` when available.)
   The texts the user saw over the loading screen ("offthewall", "nazi zombie tes...") are
   the map's own intro credits (`credit3` in its main script), which WaW shows too. Probes
   launch with `developer_script 1`, which runs `/# #/` blocks WaW players never see: test
   for the user without it.
5. `waw_setdvar` needed `setdvar` in `gsc_api.json` `compat_wrappers` (builtins T6 accepts
   reach compat only when listed). Then the loading screen closed: the player is in the map.
   No weapons: WaW's `_load` sets `level.script = tolower( GetDvar( "mapname" ) )` and
   `_loadout` gives the zombie loadout to a `nazi_zombie_` map; T6's mapname is the project's
   (`zm_ccube_waw`). Fixed: compat `waw_getdvar` answers `mapname` with the WaW map name
   (`level.waw2bo2_mapname`, from `_waw2bo2_assets`); `getdvar` added to `compat_wrappers`.
   Client scripts may need the same (`clientscripts` reading mapname): not done.
   A probe then read `zombiemode` = 1 from the first frame and `level.script` =
   `nazi_zombie_ccube_u`; `_loadout` took the zombie branch (no "No level listing") and the
   player got WaW's loadout (cz75). The probe was removed.
   Open: pressing Escape froze the game (process alive, log silent). `cl_paused`/`sv_paused`
   read 0/0 before the pause; suspect T6 paused with no pause menu that resumes (WaW's
   `ingame.txt` menus are not loaded: "Could not load menufile ui_mp/ingame.txt").
6. With the loadout, the game drops at the first reload: `Could not play rumble asset
   'reload_rechamber' because it was not registered and loaded`. The rumble is named by the
   cz75 viewmodel animations' notetracks (`viewmodel_cz75_sw_reload_empty`, `..._first_raise`),
   and `rumbles.cpp` (`StageRumbles`) only collects rumbles named by weapon files
   (`*rumble` fields) and script calls. To do: collect notetrack rumbles from the staged
   xanims too, stage the WaW rumble (`rumble/<name>` + `_h/_l.rmb` graphs), and register it
   (T6 needs it registered and loaded). If WaW has no such rumble at all (it is not in
   WaW's `raw/rumble`; check the zones), measure what T4 does with a notetrack naming a
   missing rumble before choosing (report, never fake).
   Found: the cz75 notes are `rmbnt#reload_clipout`, `rmbnt#reload_clipin` and
   `rmbnt#reload_rechamber` (raw v17 note sections of the map's xanims). WaW ships no
   `rumble/reload_*` (Mod Tools `raw/rumble`, stock iwds, the map's zones and iwd). T6's
   notetrack prefix table (`t6zm.exe`, beside "detach clip left") holds `rmbnt#`; WaW's
   (`CoDWaW.exe`, beside "No XModel loaded for item index") holds only `sndnt#`, `footstep_`,
   `dogstep_`, `sound_` and `anim_gunhand`, and no `rmbnt#` string exists in `CoDWaW.exe` or
   `sp_tool.exe`: in WaW the note played nothing. Fixed for now (the user's call: ignore the
   rumble, don't crash): `IgnoreRumbleNotes` (`rumbles.cpp`, run by `StageRumbles`) renames
   every staged `rmbnt#<name>` note to `rmbnt_<name>` (same length, frames, count and order),
   reported as `XANIM_RUMBLE_NOTE_IGNORED` and in the content report's `rumbles.ignored_notes`.
   Decompiled proof: in `t6zm.exe` (Plutonium) the client notetrack handler `sub_79E960`
   ends with `strncmp(note, "rmbnt#", 6) == 0` -> `sub_4DCCA0(..., note + 6, ...)` ->
   `sub_7BA580`, which raises `sub_6013A0(1, "Could not play rumble asset '%s' because it was
   not registered and loaded.")` when the name is not registered. In `t4sp.exe` the handler
   `sub_442320` (called from `sub_461170`, `sub_4621E0`) compares the note, with the
   case-insensitive `strnicmp` `sub_5F69E0`, against `anim_gunhand = "left"/"right"`,
   `footstep_`, `dogstep_`, `sound_`, `end` and `sndnt#` only, and `t4sp.exe` holds no
   `rmbnt` string: no rumble branch.
   The "nazi zombie tes" text stays on screen: check the map's credit HUD (`credit*`) in WaW
   for how it ends.

How to iterate: `native/build/waw2bo2n.exe build-map --settings-file <ccube settings>` (about
4 min), `waw2bo2n package <build>/stage zm_ccube_waw --bo2 <BO2> --work <build>/mod_build`
installs; launch with `+set developer_script 1 +set logfile 2 +devmap zm_ccube_waw` (see the
Plutonium launch memory); delete `console_zm*.log` before each launch. When the BO2 compiler
rejects a script, the linker stops at the first one: compile each staged script on its own to
see them all.

Seen in the second probe's log, still to do:

- `clientscripts/mp/_vehicle.csc`, `_dogs.csc` "Could not load scriptparsetree" and
  `soundNotify` stubbed: T6 code or BO2 client glue expects them; check whether WaW's
  `clientscripts\_dogs` / `_vehicle` should be ported there (they exist in WaW).
- `shock/*.shock` rawfiles not found (WaW shellshock files are not staged), and
  `bg_shock_viewKickPeriod` 0 out of range: port WaW's shock files.
- Reported stubs worth a compat builtin with WaW's semantics: `getdifficulty`,
  `issaverecentlyloaded`, `iscoopepd`, `createthreatbiasgroup`, the ~120 server stubs listed in
  the build log (`UNSUPPORTED_GSC_API`); unsupported weapons `m1garand`, `m8_white_smoke`,
  `mk6_laser` (WaW `_loadout` default guns: probably harmless in zombies, check).
- Then a playthrough: rounds, spawning, doors, box, perks, power-ups, last stand, dogs; then
  zbarrier windows (question 5: BO2's `_zm_blockers` no longer runs, the map's window code
  expects WaW board chunks), and the compat threads `waw_window_paths`,
  `waw_zone_bookkeeping`, `waw_revive_waypoints`.
- BO2's gametype (`zclassic`, `_zm_gametype`) still runs first: question 2.
- Dead code once whole-map holds: `StageZoneMain`, the staging functions
  (`staging.cpp`), `StageBo2PerkSupport`, `EnsureOwnedClientBootstrap`, `HookBo2Main`,
  `HookBo2Animtrees`, the non-whole `PortMapImpl`; move their `gsc_api.json` reads to structs
  (user asked: C++ structs over JSON).
- Other maps after Cheese Cube: Nacht, Verruckt, Shi No Numa, Der Riese, Project X, one
  framework map (ZCT/UGX). Update CLAUDE.md section 1 and `docs/CONVERT_THE_WHOLE_MAP.md`
  when the injection path is gone.

### Startup order

So in T6 the gametype's `main` runs **before** the level script's `main`, and
`CodeCallback_StartGameType` after it. WaW's map `main()` sets `level.callback*` itself
(`level thread maps\_callbacksetup::SetupCallbacks()` in Der Riese), so the map's pointers,
set during its `main()`, are the ones `CodeCallback_StartGameType` and later callbacks
dispatch to, as long as the gametype that ran first does not depend on its own. The gametype
file itself (`zclassic`) is BO2's `_zm_gametype`; what it must still do for the engine is
question 2.
