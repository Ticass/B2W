# B2W desktop guide

## Quick start

[Download WawConverter-Windows.zip](https://github.com/Ticass/B2W/releases/download/v0.2.12/WawConverter-Windows.zip)
from the [v0.2.12 release](https://github.com/Ticass/B2W/releases/tag/v0.2.12).
Choose the portable ZIP asset rather than GitHub's source-code archives.

1. Extract the entire portable Windows ZIP into a writable folder. Keep
   `B2W.exe`, `waw2bo2n.exe` and the folders beside them together.
2. Double-click **B2W.exe**. Visual Studio is not required for the portable
   download; the converter, its native tools and the Visual C++ runtime are
   included.
3. Open **Setup**. Check the automatically detected WaW and BO2 folders. Browse
   to your installations if needed. BO2 Mod Tools must be installed with BO2.
4. In **Mod Builder**, browse to your WaW map's original `.ff` file. Leave its
   `mod.ff` and IWD archives beside it. The BO2 map name is filled in for you.
   Use **Map Details & Artwork** to set the title and description and upload
   Blit (512 × 256 with transparency), Large (2048 × 2048), and Blur (2048 × 2048).
   The tab previews map selection, lobby, and loading artwork. Large supplies
   the loading image and the 256 × 256 lobby thumbnail.
5. Click **Build Map**. Missing or stale shared game assets prepare automatically.
   **Extract All** in Setup can prepare them in advance. The tool creates its own working folders, runs each
   conversion stage, shows progress, and records the build logs.
6. Review **Reports**. Close BO2, then click **Install to Plutonium**.
7. Click **Launch Map** and playtest the conversion.

Game content and proprietary Mod Tools are still required. The Setup list
identifies missing files before a build starts. WaW Mod Tools source FX
recovery is optional and disabled by default in the desktop app.

![B2W Setup tab showing game paths and prerequisite status](images/b2w-setup.png)

The launcher (`B2W.exe`) and the converter (`waw2bo2n.exe`) are native
programs; no Python or PowerShell is needed. The Linux package runs the same
programs through Wine. See `LINUX.md` for launch instructions and verification
limits.

## Familiar mod-tools workflow

- **Mod Builder:** source map, output name, Build Map, build checklist,
  Install to Plutonium, and Launch Map.
- **Map Details & Artwork:** title, description, three image uploads,
  required resolutions, validation, and approximate in-game previews.
- **Setup:** saved game paths, automatic Steam library detection, prerequisite
  checks, and optional advanced paths for custom native tool builds.
- **Reports:** staging errors, unsupported features, compatibility decisions,
  and the complete conversion report.
- **Build Console:** live stage messages and converter output, with Save
  Console and Clear Console controls. Native tool details are saved to log
  files; the newest log tails are shown if a build fails.
- **Stop Build:** stops the launcher's build process and its child tools.

Builds are kept separate from installed maps. The launcher records success
only after native stages, material verification, and packaging complete.
Install and Launch unlock when the corresponding output exists.

Settings and build files default to `%LOCALAPPDATA%/WawConverter/`. Each source
map and game-installation pair has separate intermediate files. Custom-map
source changes invalidate that source's dump. The updated Extract All workflow
checks stock cache freshness at build time and automatically prepares missing
or stale caches. See [Extract All](EXTRACT_ALL.md).
Select **Refresh source files** to force a fresh extraction when troubleshooting.
It only re-extracts the WaW fastfiles; every build still re-stages the map,
which rewrites the translated files under `stage/zone_raw/<map>/` (scripts in
`maps/mp/waw/` are deleted and translated again from the WaW sources).

To get past a failing step by editing those staged files (for example
commenting out a line the BO2 script compiler rejects), edit them in
`<work>/<map>_<id>/stage/zone_raw/<map>/`, then build again with **Resume: keep
my edits to the staged files**. The build skips staging and reruns linking,
script compilation and the audits. Resume falls back to a full staging (and
says why) when the last staging did not finish, or when the map sources, build
options or converter version changed since; your edits are then replaced.
Edits made in `mod_build/` or `package/` are always regenerated.
Installed maps live in `%LOCALAPPDATA%/Plutonium/storage/t6/mods/<map>/`.

## Run from source

The console reports staging phases, asset counts, and phase durations. Enable
**Verbose Console** before starting a build or extraction to show individual
asset names and stream native extractor/linker output. The choice is saved.
Quiet subprocesses report their PID, total elapsed time, and time since the
last output every 15 seconds. These messages confirm the process is still
running; they cannot establish whether it is making progress. Console activity
is also written to the build or extraction log.

Build the native tools and the converter once (Visual Studio 2022 or newer
with the C++ workload), then double-click `Launch Mod Tools.bat`, which starts
`native/build/B2W.exe`:

```powershell
powershell -ExecutionPolicy Bypass -File tools\restore_native.ps1
```

See `USAGE.md` for what the build restores and the command-line interface.

## Build the portable package

For maintainers, after `tools/restore_native.ps1` and with FFmpeg in
`tools/bin/ffmpeg.exe` (`tools/fetch_wheel_binary.ps1` fetches the pinned
build the release uses):

```powershell
powershell -ExecutionPolicy Bypass -File tools\package_windows.ps1
```

Outputs: `work/desktop_dist/WawConverter/B2W.exe` and
`work/desktop_dist/WawConverter-Windows.zip`. The archive includes the
converter, native tools, compatibility data, the Visual C++ runtime, licenses,
and native corresponding source archives. It does not include extracted game
assets or proprietary Mod Tools.

This remains a development preview. A successful build is followed by source
comparison and playtesting; inspect Reports for unsupported map features.

## Updates

Setup > **Updates** chooses the release channel B2W follows:

- **Stable**: the weekly release, the recommended download.
- **Nightly**: built every night from the newest merged fixes.
- **Test build**: a fix branch that is not merged yet. Pick it to try a fix,
  then go back to Nightly or Stable.

B2W checks the channel when it starts (untick **Check when B2W starts** to
stop that) and on **Check now** or Help > **Check for updates**. When the
channel offers another build, a bar under the menu offers **Update and
restart** (or **Switch to ...** after changing channel). B2W downloads the
package, checks its SHA-256 checksum, unpacks it next to its folder
(`WawConverter.new`), closes, and `B2WUpdate.exe` swaps the folders and starts
the new B2W. Your settings and builds live in `%LOCALAPPDATA%\WawConverter`
and are not touched; files you put inside the WawConverter folder yourself
are carried over. The build before stays in `WawConverter.previous`:
**Roll back to ...** in Setup > Updates returns to it (and keeps the newer one
there, so you can return). The updater's log is
`%LOCALAPPDATA%\WawConverter\updates\update.log`.

The folder that holds WawConverter must be writable (Documents or Desktop,
not Program Files); otherwise B2W offers the release page instead. Builds you
compile yourself (`Local build`) never update. On Linux the same updater runs
through Wine and keeps the `WawConverter` launch scripts.

## Gameplay options
In Mod Builder, **Use BO2 stock perks (maps with BO2 perks only)** opts into
stock BO2 perk behavior, including solo Quick Revive. It is saved with the
settings and defaults to off. Enable it for Nuketown, then build and install
the resulting map. Maps with custom perks should keep it off.

## Build failures

Conversion uses all available logical CPUs for independent asset batches by
default. Images, shader compilation, and native audio decoding run concurrently;
CPU-heavy lightmap pages run in separate processes. Source precedence, shared
reports, and conflicting audio outputs are checked in a fixed order. The console
shows the worker count for each batch. Repeated identical shader programs reuse
compiled bytecode within the build.

Set `WAW2BO2_WORKERS` to limit conversion and extraction concurrency (for example,
`1` for a serial diagnostic build). `WAW2BO2_EXTRACT_WORKERS` overrides it for
extraction only. Changes apply to the next build; a running packaged executable
needs the updated tool. Staging dependencies and native zone linking still have
sequential work, so full CPU utilization is not expected during every phase.

Failed builds automatically create a diagnostics ZIP containing the console,
native-tool logs and conversion reports. Use **Reports → Save Diagnostics**
to save one file for support. Extract All failures also produce diagnostics
when no map is selected. Game fastfiles and source assets are excluded.

Models whose definitions and mesh geometry come from different WaW zones are
resolved automatically. If required geometry is absent from both the map and
stock WaW assets, the report identifies the model and missing mesh explicitly.
