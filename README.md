# Toontown 3DS

Unofficial native Nintendo 3DS client for [Open Toontown](https://github.com/open-toontown/open-toontown),
written in C++ on devkitARM + libctru + citro3d/citro2d. Targets **Old 3DS** as the
baseline; New 3DS gets optional extras only.

> Toontown Online assets belong to The Walt Disney Company. The baked assets in
> `romfs/baked/` and the `ref/resources` submodule are included as-is and are **not**
> covered by this project's MIT license; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Prerequisites

1. **devkitPro** with the 3DS packages
   (<https://devkitpro.org/wiki/Getting_Started>).
   - If pkg.devkitpro.org is unreachable for you (it served us a Cloudflare block
     page), [tools/toolchain/bootstrap_from_source.sh](tools/toolchain/bootstrap_from_source.sh)
     builds the same toolchain from GitHub/GNU sources into `~/devkitpro`, without
     sudo, in about 30 to 60 min. The script collects the exact steps that worked on our
     machine but has not yet been re-run end to end from a clean state.
   - Otherwise, on macOS install the `devkitpro-pacman` .pkg, then:
   ```bash
   sudo dkp-pacman -S 3ds-dev
   ```
   and add to your shell profile:
   ```bash
   export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM PATH=/opt/devkitpro/tools/bin:$PATH
   ```
2. **For .cia builds:** `makerom` and `bannertool`. The Makefile looks in
   `$DEVKITPRO/tools/bin` first, then on `PATH`. A devkitPro `3ds-dev` install normally
   puts both there already; check with `ls $DEVKITPRO/tools/bin`. If they are missing,
   download the release binaries yourself (the Makefile does not fetch anything):
   - `makerom`: <https://github.com/3DSGuy/Project_CTR> (Releases page)
   - `bannertool`: <https://github.com/Steveice10/bannertool> (Releases page; use a
     maintained fork if upstream is stale)

   Put them in `$DEVKITPRO/tools/bin` and make them executable. Plain `make` does
   not need them. `make cia` stops with a message naming the missing tool.
3. **For the asset pipeline (Phase 1+):** Python 3.12 + stock `panda3d==1.10.15`.
   ```bash
   uv venv -p 3.12 .venv
   uv pip install --python .venv panda3d==1.10.15
   ```
4. **Upstream reference repos** live in `ref/` as pinned, shallow git submodules.
   You need them only to re-bake assets or regenerate `dc_generated.h`. The
   resources submodule is about 670 MB:
   ```bash
   git submodule update --init --depth 1
   ```

## Build

The frame scheduler uses the internal citro3d 1.7.1 queue wait
`C3Di_RenderQueueWaitDone` after submission. Recheck that symbol and its
queue-clearing semantics before updating citro3d. Run the pacing checks in
`tools/perf_test/round_host.sh` and test HOME Close on both device profiles.

Pre-baked Phase 1 assets are committed in `romfs/baked/`. To re-bake them from
`ref/resources` (needs the submodules and the Python venv), run:
```bash
make assets
```
Then build. Plain `make` produces `toontown3ds.3dsx` (Homebrew Launcher):
```bash
make
```
and

```bash
make cia
```
produces the small development `toontown3ds.cia` for use with external data.

### Build a single installer

After `make`, point `DATA` at the complete baked game data directory. It
must contain the current TTC zone, all 37 zone and minimap sets, the 539
interiors, character packs, sound, and the other game assets. "Bake the
SD data set" below lists the bakers.

When baking the release assets, enable `TT_ATLAS_WORLD_DETAIL=1` for
the 23 verified zones in `tools/pipeline/near_detail.py` and
`TT_ATLAS_TTC_DETAIL=1` for zone 2000. The first option uses tile IDs
from the current source art and layout. Revalidate them after art changes.
Check the result in the pipeline virtual environment with
`TT_DETAIL_ZONES=/path/to/complete/data/zones python -I -B tools/pipeline/test_near_detail.py`.

```bash
python3 -B tools/release/test_stage_game.py
DATA=/path/to/complete/data tools/release/build_one_scan_cia.sh
```

The script needs Python 3, makerom and bannertool on PATH. It stages a
fresh RomFS and verifies the memory profile, hashes and every staged file
before replacing `toontown3ds-one-scan.cia`. Staging fails unless all 36
MiniGolf holes have their `golf/hole_<id>.ttm` and `.gph`, and every
Country Club floor has its rooms and, for the three hedge maze rooms, the
`.tmz` descriptor, section and hedge models and the maze collision.
The client release version is in `VERSION`. `make` embeds it with the
source commit (`TT3DS-BUILD <version> <commit>`, also logged at boot).
The script refuses uncommitted tracked changes or an ELF built from another
commit, writes the version to the TMD and the title's long description, and
checks the TMD version and the build id in the finished CIA. Bump `VERSION`
for every release. Allow space for the staging copy and the installer. Pass an output path as the first argument to
choose another name. Set `STAGE` to an unused path to retain the staged
tree for inspection. No server configuration or DSP firmware belongs
in the game data.

### Assemble a developer SD card

To assemble the SD-card tree (the 3DSX, the SD data set and a placeholder `server.txt`)
in `dist/sd/`, run `make` and then:
```bash
tools/dev/make_sd_package.sh
```
It mirrors `sdmc-out/3ds/toontown3ds/data/` with rsync, prints the size and leaves
`server.txt` alone if you already edited it. Options: `--src DIR` (another data root),
`--3dsx FILE`, `--out DIR`. `dist/` is gitignored.

## Install on a 3DS

**Single installer.** Install the full CIA directly. No game data copy or
patch is needed. Old data files can stay in place. This build streams
assets from its own RomFS, including the updated Toon HQ doors. It still
reads your local server settings and uses the console's DSP firmware for
sound. See steps 4 and 5 below. Check the release notes in
[docs/release-1.0.md](docs/release-1.0.md) for the changes and known issues
of each version.

Install it in one of two ways. Both need [FBI](https://github.com/Steveice10/FBI)
on the console.

- **QR code.** Open the release entry that publishes the installer, its
  SHA-256 and its QR code. In FBI choose *Remote Install*, then
  *Scan QR Code*, and point the camera at that QR code. FBI downloads and
  installs the title. Use this only when the QR code points to an HTTPS
  address: FBI cannot check the download against the published SHA-256.
- **Download and check.** Download the installer CIA on a computer and
  compare its SHA-256 (`sha256sum file.cia` on Linux, `shasum -a 256 file.cia`
  on macOS, `certutil -hashfile file.cia SHA256` on Windows) with the value in
  the release entry. Copy it to the SD card, then in FBI choose *SD*, select
  the file and choose *Install CIA*.

The installed title is **Toontown 3DS** by toontown-3ds contributors, program
ID `000400000F7A3D00`. Its long description and a `boot: TT3DS-BUILD` line
in `sdmc:/3ds/toontown3ds/log.txt` name the client version and source commit.

**Development builds.** Copy the contents of `dist/sd/` to the root of the SD card. Merge the `3ds` folder,
do not replace it. The result looks like this:

```
sdmc:/3ds/toontown3ds/toontown3ds.3dsx   Homebrew Launcher app
sdmc:/3ds/toontown3ds/data/             external game data for development
sdmc:/3ds/toontown3ds/server.txt        server settings (see below)
```

1. **3DSX (Homebrew Launcher).** Launch "Toontown 3DS" from the Homebrew Launcher. It
   finds `/3ds/toontown3ds/toontown3ds.3dsx` by the folder-per-app convention.
2. **Development CIA (FBI).** Build `toontown3ds.cia` with `make cia` and copy it to the SD card,
   in any folder on the card. In FBI, choose *SD*, select the file, then *Install*.
   This small CIA reads the same `sdmc:/3ds/toontown3ds/` data folder, so the data set still
   has to be on the card.
3. **SD data set.** It holds every toon species and clothing pack, the streets, all
   539 building interiors, the playgrounds with their music and the character and
   boat assets. Without it you only get the default toon and the TTC playground from
   RomFS. See "Bake the SD data set" for how to produce it.
4. **Sound.** Dump the DSP firmware once with the "DSP1" homebrew
   (`sdmc:/3ds/dspfirm.cdc`). Without it the game runs silently.
5. **Multiplayer: `server.txt`.** The game reads `sdmc:/3ds/toontown3ds/server.txt` at
   startup. It is `key=value` per line, `#` starts a comment, and a missing file or
   unknown key falls back to the defaults:

   ```
   host=192.168.1.20   # LAN IP of the PC running tools/server/start.sh
   port=7198           # astrond client agent
   token=my-toon       # any token works on a dev server; each one creates an account
   online=1            # 0 = offline, no network at all
   ```

   Without a local override the client uses the built-in settings in
   `source/core/config.h`. For LAN development, use the PC's LAN address
   and allow TCP 7198 through its firewall.

## Bake the SD data set

The baker scripts need the upstream submodules and the Python venv from the
prerequisites (Python 3.12, `panda3d==1.10.15`). Run from the repo root:

```bash
make assets                 # bake_phase1.sh: TTC boot set into romfs/baked/,
                            # toon parts into sdmc-out/3ds/toontown3ds/data/toon/
.venv/bin/python -I tools/pipeline/bake_street.py --zone all   # zones/*.tz: the 26 playgrounds, streets and Goofy Speedway
.venv/bin/python -I tools/pipeline/bake_coghq.py --zone all    # zones/*.tz: the 10 Cog HQ zones
.venv/bin/python -I tools/pipeline/bake_street.py --zone 20000 # zones/20000.tz: the Toontorial street
.venv/bin/python -I tools/pipeline/bake_hoods.py              # zones/*.ttm|ttc and audio/<zone>.tsnd (playground music)
.venv/bin/python -I tools/pipeline/bake_minimap.py            # zones/*.tmap (run after bake_street)
.venv/bin/python -I tools/pipeline/bake_suit_paths.py         # zones/*.tsp (cog walk graphs)
.venv/bin/python -I tools/pipeline/bake_boat.py --resources ref/resources  # Donald's Dock boat
.venv/bin/python -I tools/pipeline/bake_street.py --zone 1000 --separate-boat  # 1000.tz without the boat
.venv/bin/python -I tools/pipeline/bake_interior.py --all     # interiors/ (537 standard rooms)
.venv/bin/python -I tools/pipeline/bake_interior.py --tutorial  # interiors/20501 and 20502 (Toontorial)
.venv/bin/python -I tools/pipeline/bake_char.py              # chars/ (classic characters)
.venv/bin/python -I tools/pipeline/char_paths_bin.py sdmc-out/3ds/toontown3ds/data/chars  # chars/*.tcp walk graphs
```

Order matters. `bake_minimap.py` reads the zone files, so run it after every
zone bake above, and the 1000 street bake is redone after `bake_boat.py`.
Those steps give the 37 zone sets and 539 interiors.

The single installer needs every other data group too. Facility rooms come
before their floors, and the floors carry the Country Club maze collision:

```bash
.venv/bin/python -I tools/pipeline/bake_level.py                # level/: factory and every mint, DA office and club room (.tz .tlv, maze .tmz)
.venv/bin/python -I tools/pipeline/bake_level_props.py          # level/ props and their sounds
.venv/bin/python -I tools/pipeline/bake_facility_floors.py      # level/floors/*.tlf (run after bake_level.py)
.venv/bin/python -I tools/pipeline/bake_golf.py                 # golf/hole_<id>.ttm for all 36 HoleInfo ids, kart, putter
.venv/bin/python -I tools/pipeline/bake_golf_physics.py         # golf/hole_<id>.gph for all 36 ids
```

The remaining groups each have their own baker, documented in AGENTS.md
section 8 and the design note named there: `bake_factory.py` (factory/),
`bake_mintoffice.py` (mint/, stage/), `bake_boss.py` once plain and once each
with `--cfo`, `--cj` and `--ceo` (boss/), `bake_cogbldg.py`, `bake_cog_exterior.py` and
`bake_hq_elevators.py` (cogbldg/), `bake_cogdo.py` (cogdo/), `bake_estate.py`
(estate/), `bake_fishing.py` and `bake_fishing_ripples.py` (fishing/),
`bake_minigame.py`, `bake_diving_crab.py` and `bake_target_scene.py`
(minigames/), `bake_racing.py`, `bake_racing_karts.py`, `bake_racing_props.py`
and `bake_race_town.py` (racing/), `bake_clerk_karts.py` (clerks/),
`bake_butterfly.py` (butterfly/), `bake_suit.py` (suit/), `bake_props.py` and
`bake_suit_props.py` (props/), `bake_toon_hands.py` (toon/) and `bake_audio.py`
(its SD sounds go to audio/). `bake_street.py` writes
animprops/ itself. `tools/release/stage_game.py` names the first missing file
when a group or required set is incomplete. Output goes to `sdmc-out/3ds/toontown3ds/data/`, which
`tools/dev/make_sd_package.sh` packages. The bakers are deterministic. Each one prints a
budget report and fails if a budget is exceeded. `bake_audio.py` (footstep and UI
sounds) writes to `romfs/baked/audio` by default. Pass `--out` to write elsewhere.

## Run the local server

The client talks to a real Open Toontown server (astrond, UberDOG and AI). It runs on
your PC from `ref/`:

```bash
tools/server/setup.sh       # once: venv and the Open Toontown Panda3D fork (builds it,
                            # about 10 min on an M1 Max; needs Rosetta for astrond)
tools/server/start.sh       # client agent on 0.0.0.0:7198
tools/server/stop.sh
tools/server/start.sh --reset   # wipe accounts and toons first
```

`start.sh` needs `ref/open-toontown` and `ref/resources`. The prebuilt `astrond` is
x86_64, so on Apple silicon it runs under Rosetta. Logs go to `tools/server/logs/`.

On Linux x86_64, run `tools/server/setup_linux.sh` once instead of `setup.sh`. It needs
only curl and git (no sudo, no system compiler): it fetches a conda-forge toolchain with
micromamba into `tools/server/.deps/`, builds `astrond` from Astron and the Panda3D fork
from source, and creates `tools/server/.venv`. `start.sh` and `stop.sh` work on both
systems.
Test the server from the PC with `tools/server/smoke_test.py` before you involve the
3DS. Then set `host=` in `server.txt` to the PC's LAN address.

## Autotest triggers (scripted test pass)

The game runs a scripted pass when one of these empty files exists on the SD card (names
from `source/core/autotest.cpp`):

| File | What it runs |
|---|---|
| `sdmc:/3ds/toontown3ds/autotest_fe` | front end: title, Play online, Make a Toon, create, run in the world |
| `sdmc:/3ds/toontown3ds/autotest` | world script: moves, jump, tabs, stress 8 to 64 toons, treasure, NPC, doors, tunnels, teleports |

`autotest_fe` takes precedence if both exist. Create an empty file with, for example,
`touch /Volumes/<card>/3ds/toontown3ds/autotest` on the mounted card. The game log is
written to `sdmc:/3ds/toontown3ds/log.txt`.

## Run in Azahar

Load `toontown3ds.3dsx` via File → Load File, or install the `.cia` with
`azahar -i toontown3ds.cia`. Use the Old 3DS system model (Emulation → Configure →
System → *Old 3DS*) for all budget measurements. An unattended scripted test exists;
see [docs/test-log.md](docs/test-log.md). Record results there.

## Controls

| Input | Action |
|---|---|
| Circle Pad | run (up/down) / turn (left/right) |
| B (hold) | walk |
| A | jump |
| L / R | orbit camera |
| C-Stick | orbit/pitch camera (New 3DS only) |
| D-Pad left/right or touch | switch bottom-screen tab |
| X | Chat tab |
| Y | Map tab |
| START | quit |

## Layout

| Path | Purpose |
| --- | --- |
| `source/core` | memory budgets, timing, logging, APT/lifecycle |
| `source/render` | citro3d world renderer, citro2d UI (Phase 1) |
| `source/world` | baked zone loading, collision, toon controller (Phase 2) |
| `source/net` | Astron client protocol, DC subset (Phase 3) |
| `shaders` | PICA200 `.v.pica` vertex shaders |
| `tools/pipeline` | offline bam/DNA → 3DS asset baker (Python) |
| `tools/dev` | dev helpers (render-target dump decoder) |
| `tools/toolchain` | from-source devkitARM bootstrap |
| `meta` | icon, 3D HOME banner (`banner.bnr` / `banner.cgfx`), CIA `app.rsf` |
| `tools/banner` | Regenerate HOME Menu CBMD + BCWAV from `ref/resources` (see `tools/banner/README.md`) |
| `ref` | upstream submodules: open-toontown (code) and resources (assets) |

## License

This project's code is MIT-licensed ([LICENSE](LICENSE)). Parts derived from Open
Toontown keep its BSD 3-Clause notice, and the Toontown game assets remain Disney's.
See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
