# B2W (WawConverter): rules every session follows

B2W converts World at War custom Zombies maps into Black Ops II Zombies mods for Plutonium T6.
It is a general-purpose converter: every rule below is a **converter** rule that must work for
arbitrary WaW maps, never a fix for the map in front of you. Ask "will this work for any WaW
map?", not "does this make the current map run?".

These rules win over older documents. `GUIDELINES.MD` and `docs/CONVERT_THE_WHOLE_MAP.md` give
the background and examples; where they read otherwise, this file is right.

## 1. The map's code drives; BO2 is engine glue

The goal: the map's own scripts run its game (rounds, spawning and the zombie count, zombie AI
init/think/damage/death, zones, box, wall weapons, doors, perks, power-ups, score, last stand,
dogs, traps, its own helpers), with the source's order, threads, waits, flags, notifies and
function pointers (`level.round_spawn_func`, `level.*_func`). BO2 supplies only what T6 itself
requires.

**How the port does it today** (hooking into BO2's framework; update this section when that
changes, not before):

- **BO2's template map runs, and the map hooks into it.** The converted level script keeps BO2's
  template `main()`, which calls `maps\mp\zombies\_zm::init()`. `HookBo2Main`
  (`native/src/gsc/port/generators.cpp`) inserts `<map>::waw_main_pre()` before that call and
  `level thread <map>::waw_main_post()` at the end of BO2's main.
- **The map's `main()` is split at its `maps\_zombiemode::main()` call** (`SplitMain`,
  `translator_hooks.cpp`). `waw_main_pre` holds `compat::init()`, the framework level state, the
  map's functions set in place of BO2's before `_zm::init` calls them, and everything the map's
  `main()` does before `_zombiemode::main()`. The call itself is dropped: BO2's `_zm::init`
  stands in for it. `waw_main_post` runs the map's `_zombiemode::main` inits of its own scripts,
  what the map adds to `_load::main` (BO2's `_load` replaces WaW's), the map's `_zombiemode`
  overrides of what `_zm::init` set, the spawner lists, waits for `initial_players_connected`,
  then runs the rest of the map's `main()`. A map with no `_zombiemode::main()` call runs its
  whole `main()` before `_zm::init`, reported.
- **`replacefunc` puts the map's functions in place of BO2's.** `native_replacements` in
  `src/waw2bo2/compat/gsc_api.json` names BO2 framework functions where WaW called the map's own
  function; the port generates `waw2bo2_native_<script>_<fn>` wrappers and
  `replacefunc( <BO2 function>, <wrapper> )` before `_zm::init`. `keep` lists BO2 calls that
  still run first, each with its reason. Quote triggers hook the same way at BO2's call.
- **`gsc_api.json` decides what is the map's and what is BO2's:**
  - `core_scripts` maps WaW framework scripts to their BO2 counterparts
    (`maps\_zombiemode` -> `maps\mp\zombies\_zm`, `null` when BO2 has none).
  - `preserved_scripts` are ported whole and run as the map's code (spawner, perks, dogs,
    weapons, zone manager, score, ...). `preserved_template_inits` removes the BO2 template
    lines that would start BO2's counterpart on the same entities, each with its reason.
  - `source_driven` scripts: calls into them run the map's own function; `glue` lists the
    functions that stay BO2's because T6 or BO2's player/AI plumbing owns the job, each with
    its reason.
- **Check it on every build:** `framework_coverage.md` and `FRAMEWORK_BO2` warnings list what
  still runs BO2's code. Every "bo2" row that is not engine glue is work to do.

**Rules for changing it:**

- **Prefer the map's code over BO2's.** When a system still runs BO2's version, move it to the
  map's: port the script (`preserved_scripts`), make its calls source-driven, or replace BO2's
  function with the map's. Don't lift a source formula into a BO2 hook (`max_zombie_func`) or
  run a BO2 system beside the map's.
- **The map's code is whatever the map ships**, newest first: `<map>_patch.ff`, the map zone,
  the mod's iwds, then stock WaW. A mod framework (ZCT `zct_*.iwd`, UGX `maps/_ugx*`, a custom
  `_zombiemode.gsc`) is the map's code: port it like any other, no framework-specific logic.
- **Values come from the map's data**, newest first: patch zone, then tables
  (`mp/zombiemode.csv` overrides `set_zombie_var` literals), weapon files, then script literals.
  Trace how WaW resolves a value at runtime before trusting a literal.
- **BO2 only where T6 itself requires it:** actor and player creation, native AI and ASD
  animation playback, engine callbacks, LUI. Each piece of glue is listed in `gsc_api.json`
  (`source_driven` `glue`, `native_replacements` `keep`) with the reason T6 needs it. The one
  approved game-logic exception: windows (exterior_goal barriers) stay BO2 zbarriers because of
  T6's entity budget. Never extend it.
- **Compat is for engine semantics only:** WaW builtins T6 lacks, notifies the T4 engine sends
  and T6 does not, builtins that behave differently. Never a game rule in compat or in C++:
  those rules are in the map's scripts, so run them.
- **When the map's code does not port, fix the port** (a compat builtin with WaW's semantics,
  a translator rule for the statement shape, a `level.waw_*` field where BO2 uses the same
  name) or report it. Never fall back to BO2's game logic, never quietly.
- **Red flags:** BO2's version of a system running for a map that defines its own; a comment
  saying "WaW does X" without naming the source function and call site; a map or framework
  name deciding behaviour; a compat function recomputing a game value (health, counts, costs,
  timers); a hand-written rule fixing another hand-written rule; asking whether to port a map
  system (port all of it).

## 2. GSC: know the T4 language

- **The T4 grammar and VM are documented in `docs/T4_SCRIPT_LANGUAGE.md`**, read from
  `t4sp.exe` and proven on 1172 scripts. Know it before translating: lower-case keywords, no
  `foreach`/ternary/`do`; arguments evaluate last to first; a fault makes the expression
  `undefined` and the thread goes on; `if ( undefined )` runs its body; T4's 2.5 s loop
  watchdog (`waw_watch`); the measured T4/T6 VM differences (`&&`/`||` values, vectors,
  `switch`, array comparison, ordering) and their `waw_*` rewrites.
- **Translate through the parser, not text.** Today the port is token rewrites
  (`native/src/gsc/port/rewrites.cpp`, `translator_*.cpp`, `SplitMain`) plus the AST
  (`native/src/gsc/ast.*`, `parse.*`) and its semantic passes (`port/types.*`, `vm_rules.*`,
  `link_check.*`). New translation rules go on the AST and the semantic passes; never regex or
  string surgery on GSC source. Read whole statements: every argument matters
  (`set_zombie_var( name, 10, 100 )` has a divisor). If a shape can't be read, report it with
  the file and line; don't guess.
- **Same name is not same behaviour.** A BO2 function with a WaW function's name
  (`is_player_valid`) runs BO2's logic: the map's function runs. Derive equivalence from source
  and engine behaviour, never from names or signatures.
- **Check translated scripts:** `waw2bo2n gsc-check`, `gsc-link` (T6 rejects unresolved calls
  at load), and `gsc-port` over the map corpus (`tools\build_gsc_corpus.ps1`).

## 3. Bring everything the map ships

- **Port every asset and script the map ships:** scripts, sound aliases (all of them, not just
  the ones a script names literally), client tables, CSVs, weapon files, models, XAnims, FX,
  materials, images, menus, destructibles. Trim only for a measured engine limit, and report it.
- **WaW asset lookup order:** the map's zones (`<map>.ff`, `_patch.ff`, `mod.ff`, localized
  zones, mod iwds), then the zones WaW always loads (`common.ff`, `code_post_gfx.ff`,
  `patch.ff`, stock iwds), then other stock WaW zones (reported `WAW_STOCK_ASSET`), then WaW
  Mod Tools raw sources (reported `WAW_SOURCE_ASSET`). Later iwds override earlier ones.
- **A BO2 equivalent only instead of nothing**, and for assets only, never game logic: when the
  whole WaW lookup yields nothing, or the WaW asset truly cannot be converted. Choose it from
  data (compat tables keyed on role/kind), never map-name code, and report every use
  (`BO2_FALLBACK <kind> <waw> -> <bo2>: <reason>`). Opt-in exceptions, off by default: the
  Remaster option (BO2 materials behind `bo2_`/`bo1_` names) and "Use BO2 stock perks". Never
  touch WaW's Pack-a-Punch.
- **Sound:** every audio file comes from WaW; never ship BO2 audio, not even as a fallback
  (a sound BO2 plays by name gets WaW's equivalent or silence, reported). The mix (levels,
  buses, priority, duck groups, voice limits) follows stock BO2's values for that kind of sound.
  How far a sound carries stays as the map authored it.
- **No collisions with stock BO2 names:** converted assets live in a converter namespace
  (`waw/<fx>`, `waw_fx/<material>`); scripts reach them through generated tables.
- **Nothing is silent.** Unsupported content is reported with the asset, the source file and
  location, and the reason (`UNSUPPORTED_*`, `WAW_ASSET_ABSENT`). Never drop, replace or fake
  it. Keep unknown data (KVPs, fields) instead of discarding it.
- **"The map loads" is not "the map converted".** Missing FX, sounds, animations or entities,
  substituted weapons and changed gameplay are failures.

## 4. Generic rules, derived from evidence

- **Fix the converter, never the map.** A map is a test case that exposes a missing translation
  capability; fix that capability for every map. No map-name, asset-name or framework-name
  branches. Never edit staged or installed map files by hand.
- **Data-driven:** decide by asset metadata, type, structure and engine semantics. Derive
  constants from stock game data at build time, or document how they were measured and keep a
  tool to re-measure them.
- **The reference is what the compiled map did in WaW**, not what its comments or the
  mapper's intent suggest. Know what WaW did with a missing asset (default FX, a script error)
  before choosing the converted behaviour.
- **Measure layouts; don't assume them.** Verify binary layouts, enums and flag bits against
  ground truth (stock compiled assets paired with their raw sources, statistics over whole
  datasets). Vendored headers can be wrong. Round-trip every new binary path: dump the built
  zone and compare it with what was staged.
- **Rules come from code, never from screenshots.** A screenshot or probe shows a symptom and
  aims the reverse engineering; port only behaviour found in the WaW binary or data.
- **Reverse engineering with the IDA MCP:**
  - **Never convert number bases yourself** (hex, decimal, offsets, flags, sizes): use the
    `int_convert` MCP tool whenever a conversion is needed.
  - **Derive every conclusion from actual analysis** (decompiled code, disassembly, xrefs, data
    reads), never from assumptions. Name the function or instruction a rule comes from.

## 5. Clean C++

- **The converter is C++** (`native/`: `waw2bo2n`, the `B2W` launcher, tests). No Python: the
  only Python is the Discord bot (`services/discord_support/`). Repo and CI scripts are
  PowerShell that runs in both Windows PowerShell 5.1 and pwsh 7.
- **Typed data, not JSON.** Today `util::Json` is carried through much of the converter
  (~150 source files, including the port's reads of `gsc_api.json`). New code keeps data in C++
  structs, enums and classes with named, typed fields: JSON is only a file and process format,
  parsed once at the edge (data files, settings, reports, `--settings-json`) into structs and
  serialized from structs when writing. Don't pass `util::Json` through new internal functions,
  don't use it as a bag of fields, and don't add JSON to code that doesn't need it. When you
  change code that carries JSON internally, move that path to structs.
- **Clean code:**
  - Small functions with one job, and names that say what they do.
  - Reuse what exists (`native/src/core`, the port's helpers) instead of copying it.
  - No dead code, no commented-out code, no leftover debug output.
  - Comments say *why*, and name the source: the WaW function and call site, or the
    `t4sp.exe`/`t6zm.exe` address it was read from.
  - Fail loudly: throw or report with the file, asset and reason; no empty `catch` that hides a
    failure.
- **House style:** C++20, `w2b::` namespaces, PascalCase functions and types, 4-space indent,
  braces on their own lines, MSVC `/W4` with no new warnings, and the clang-tidy lint clean
  (`native/build/w2b_lint.exe native/build --clang-tidy work/tools/clang-tidy.exe`, see
  `docs/DEVELOPMENT.md`). Keep each file's line endings.
- **Tests:** new behaviour gets Catch2 tests in `native/tests` (`native/build/w2b_tests.exe`).
  Test the generalized feature, not a map name. A test that only checks generated text is not
  proof of behaviour.

## 6. Verify, build and install

- **Verification builds** (parity, benchmarks) use Cheese Cube Unlimited only; delete them after.
- **Build means install:** `waw2bo2n build-map` only stages. For anything the user should test
  in game, package and install it (back up the installed mod first) and say plainly whether it
  is installed.
- **Rebuild from the installed build's branch**, not `main`: playtested fixes live on unmerged
  branches until the user confirms them.
- **In-game probes** measure against the real build. Never launch the game while the user says
  they are busy on the PC; queue probes and do offline work. A probe places the player once
  (`setorigin` at the start only) and then leaves them free.

## 7. Git, releases and announcements

- Each fix lives on its own branch; every push gets a public **Test build** (`test-<run>`
  prerelease, test update channel). `main` gets the midnight (Toronto) nightly; Saturday's
  promotion makes the weekly stable. See `docs/CI_CD.md`.
- Commit on the fix branch; merge to `main` only after the user has playtested the fix or says
  to. Commit or push only when asked. Never force-push or rewrite history.
- Show the user the exact text and get a yes before any Discord post.

## Workspace

- One checkout: `C:\WawConverter`. No extra worktrees or local copies (GitHub is the backup).
  Never delete a folder that may contain junctions into this checkout (`vendor\OpenAssetTools`,
  `vendor\OpenAssetToolsT6\build`, `wawModTools`, `tools\bin`, `Template maps`).
- Missing native tools: `powershell -ExecutionPolicy Bypass -File tools\restore_native.ps1`.
- Keep disk use down: delete scratch builds, A/B copies and temp folders as soon as you're done,
  and keep test series short.
- Edit files with the Edit tool. Git Bash heredocs mangle backslash escapes, and `sed -i` drops
  CRLF line endings.
