# Automated builds and releases

All builds and publication run on GitHub-hosted `windows-2022` and
`ubuntu-24.04` runners. No local runner or running PC is required.

The flow follows [t3code](https://github.com/pingdotgg/t3code)'s pipeline:
fixes are tested on their own branches, `main` only receives tested work, and
releases are cut from `main` on a schedule.

## Daily flow

1. Each fix lives on its own branch. Every push to it runs **Preview builds**,
   which packages Windows and Linux and posts a testing build announcement on
   Discord.
2. Once a fix is tested, merge it into `main` by hand. `main` never gets a
   preview build or a testing announcement.
3. At **midnight Toronto time**, **Nightly and version releases** cuts a nightly
   from `main`, publishes it as **Nightly YYYY-MM-DD** and announces it on
   Discord. A night with no new commits on `main` since the last nightly
   publishes nothing.
4. Every **Saturday at 05:00 Toronto time**, **Weekly stable promotion**
   releases Friday's nightly as the next stable version (`v0.2.14` becomes
   `v0.2.15`) and opens a pull request recording that version on `main`.

## Preview builds

**Preview builds** (`ci.yml`) runs for every push to any branch except `main`.
It can also be started by hand on a fix branch (the Discord investigation does
this for its draft PR branches); a manual run on `main` does nothing.
`tools/restore_native.ps1` builds the T4/T6 OpenAssetTools and the audio
decoder from source on a cache miss, and the converter itself on every run.
Subsequent runs with identical native sources and build scripts reuse the
OpenAssetTools builds. Cache keys include the upstream patch, vendored T6
source/build definitions, and decoder/build scripts; partial cache matches are
not used.

Each run lints the converter (clang-tidy, pinned through
`tools/fetch_wheel_binary.ps1`), runs its C++ tests, packages Windows
(`tools/package_windows.ps1`), and packages the Linux release from that same
Windows package (`tools/package_linux.sh`). Download
`windows-package` and `linux-package` from the run's **Artifacts** section on
the [Actions page](https://github.com/Ticass/B2W/actions). Artifacts remain
available for 14 days; downloading them requires GitHub login. Each push gets
its own run; later pushes do not cancel earlier builds.

A successful run is also published as the public prerelease `test-RUN_NUMBER`
(**Test build #N**, no login needed), which the Discord testing announcement
links. Only the newest 10 test releases are kept; older ones and their tags
are deleted.

## Update channels

The launcher's updater (Setup > Updates, Help > Check for updates) reads one
small file per channel from the rolling prerelease `update-channels`:
`stable.json`, `nightly.json` and `test.json`
(`https://github.com/Ticass/B2W/releases/download/update-channels/<channel>.json`,
a plain download: no API call, no rate limit). Each publish job runs
`tools/publish_channel.ps1` after its release is public, which writes the
channel's label, version, commit, branch, release tag, notes link and the
packages' URLs, sizes and SHA-256 checksums. A run older than the one that
last wrote a channel never overwrites it, so a late or rerun build cannot move
a channel back. Every build carries its channel and commit (`build.yml`'s
`channel` input, compiled into B2W and written to `build-info.json` inside the
package); the launcher offers a channel's build when its commit differs from
its own.
## Nightly releases

The schedule has two UTC times, 04:00 and 05:00. The `resolve` job keeps the one
that is midnight in Toronto (daylight saving or standard time) and skips the
other. GitHub can delay scheduled runs.

The nightly builds `main`'s commit at the time of the scheduled event; later
commits go into the next nightly, and a rerun builds the same commit. When
`main` has no commits since the latest published nightly, the run stops
without building. **Run workflow** on `main` starts a nightly by hand, built
even without new commits; it refuses any other branch.

After all package checks pass, the workflow publishes the prerelease
`nightly-YYYY-MM-DD-RUN_ID`, titled **Nightly YYYY-MM-DD**, on the
[Releases page](https://github.com/Ticass/B2W/releases). Its tag pins the
built commit; there are no snapshot or release branches. Each release contains
Windows and Linux packages, SHA-256 checksums and `build-info.json` with the
source commit and Actions run, and its notes link the changes since the
previous nightly. Nightlies do not replace the latest stable release. A failed
build publishes nothing. Publishing first uploads assets to a draft, so an
upload failure on the first attempt leaves a draft that can be completed by
rerunning the workflow. Once published, the nightly is announced on Discord
(see `docs/RELEASE_ANNOUNCEMENTS.md`).

## Stable releases

**Weekly stable promotion** (`stable-promotion.yml`) turns Friday's nightly
into the next stable release every Saturday at **05:00 Toronto time**. Like
the nightly, it is scheduled at two UTC times (09:00 and 10:00) and only the
run that is 05:00 in Toronto proceeds.

It promotes the newest published nightly dated Friday or earlier (a night
without new commits publishes no nightly, so the latest one is Friday's state
of `main`). The version is the highest `v*` tag with its patch number
incremented. On top of the nightly's exact commit it commits the new version
in `VERSION` and turns the `Unreleased`
changelog section into the version's section; when that section is missing or
empty, the commit subjects since the previous stable are used
(`tools/promote_stable.ps1`). The commit is pushed to
`release/stable/NIGHTLY_TAG` and tagged `vX.Y.Z`, then built by the same
packaging pipeline and, after all checks pass, published as the latest stable
release with that changelog section as its notes. Commits merged after
Friday's nightly wait for the next week.

Finally it opens a pull request from `release/sync-vX.Y.Z` that records the
version on `main`, moving only the shipped entries under the version heading
and keeping later ones under `Unreleased`. Merge it so nightlies carry the new
version. Pull requests opened by `GITHUB_TOKEN` do not trigger other
workflows; close and reopen it to run checks.

If no nightly qualifies, the promotion fails and publishes nothing. If the
nightly is already part of the latest stable, that week is skipped. A rerun
reuses the existing `release/stable/...` branch and version. **Run workflow**
on `main` promotes by hand, optionally with a specific nightly tag.

A stable release can still be cut by hand: update `VERSION`
and `CHANGELOG.md` on `main`, then push a version tag
such as `v0.2.15`; **Nightly and version releases** publishes it. Nightlies
retain the source version and are distinguished by their release tag and
provenance.

## Permissions

No custom secrets are required. The publish job requests `contents: write` on
`GITHUB_TOKEN`; build jobs have read access and run without persisted Git
credentials. Repository rules must allow Actions to create release tags and
releases, and to push `release/stable/**` and `release/sync-v*` branches. The
weekly promotion also needs **Allow GitHub Actions to create and approve pull
requests** enabled in the repository's Actions settings. Scheduled workflows become active once these files are on the
default branch and Actions is enabled. The old **Build Linux release** workflow
remains available to repair historical releases that already contain a Windows
ZIP.

Native upstream commits and dependency submodules are pinned to the snapshots
in `docs/USAGE.md`; Premake's executable checksum is verified. Packages include
the corresponding native source archives and license notices. CI smoke tests
check packaging, launchers, schemas and native tool presence; conversion and
gameplay verification still require game installations and playtesting.
