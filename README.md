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
     sudo, in about 30-60 min. The script collects the exact steps that worked on our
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
3. **For the asset pipeline** use Python 3.12 with stock Panda3D, NumPy and Pillow.
   ```bash
   uv venv -p 3.12 .venv
   uv pip install --python .venv panda3d==1.10.15 numpy==2.6.0 pillow==13.0.0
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

The boot assets are committed in `romfs/baked/`. To refresh them from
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

After `make`, point `DATA` at the [complete release bake](#complete-release-bake-on-linux). It
must contain the current TTC zone, all 37 zone and minimap sets, the 539
interiors, character packs, sound, and the other game assets. A partial
developer bake or a directory of changed files alone is insufficient.

When baking the release assets, enable `TT_ATLAS_WORLD_DETAIL=1` for
the 23 zones listed in `tools/pipeline/near_detail.py` and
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
before replacing `toontown3ds-one-scan.cia`. Allow space for the staging
copy and the installer. Pass an output path as the first argument to
choose another name. Set `STAGE` to an unused path to retain the staged
tree for inspection. No server configuration or DSP firmware belongs
in the game data.

### Build a full Homebrew Launcher file

After `make`, use the same complete data directory with `3dsxtool` on PATH.
Choose a new path on a host filesystem supporting hard links. The builder
links the verified file into place without replacing another build. Allow
about 2.5 GiB for the temporary staging tree and final package.

```bash
python3 -B tools/release/build_full_3dsx.py /path/to/complete/data toontown3ds-full.3dsx
```

The builder checks the executable and icon against the development 3DSX,
then verifies every embedded file against staging. The output includes
the fixed game data used by the CIA, so the game can read ahead while
leaving a room. It ignores older external game data. Keep server settings
and DSP firmware separate. To test with Homebrew Launcher, use the 3DSX
path in step 1 below. Preserve the small development file if you use
external data for testing.

Azahar ran the full 3DSX in silent mode because DSP memory was unavailable.
The full CIA initialized DSP in the same emulator. Prefer the CIA for
installation. The full 3DSX still needs a console check.

### Assemble a developer SD card

To assemble the SD-card tree (the 3DSX, the SD data set and a `server.txt` template)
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
sound. See steps 4 and 5 below.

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
   # token=            # optional, use your own existing development account
   online=1            # 0 = offline, no network at all
   ```

   Fresh SD packages use the server in `source/core/config.h`. If an older
   package left the example `host=192.168.1.20` in your settings, comment
   out that line to use the built-in server.
   On first online startup without a token, it saves a guest ID in
   `sdmc:/3ds/toontown3ds/guest.bin`. Keep this file to return to your Toons.
   Give each friend a fresh install. Sharing a guest file or token means sharing
   an account, and a second login disconnects the first. If you used an earlier
   build's shared default, the new guest starts with an empty roster. Explicit
   tokens in existing settings still take priority. For LAN development, use
   the PC's LAN address and allow TCP 7198 through its firewall.

## Bake the SD data set

### Partial developer builds

`make assets` refreshes the boot set and Toon parts. For individual
systems, run a development lane such as `bash tools/pipeline/bake_sd_all.sh interiors`.
Use `--list` to see the lanes. These commands can leave required release
files missing.

### Complete release bake on Linux

Start from a clean checkout with the pinned submodules and the Python
environment above. Keep the committed `romfs/baked`, `data/cogdo` and
`data/racing` files. The latter two directories are under
`sdmc-out/3ds/toontown3ds/`. Install Bash 4 or newer and FFmpeg.
The knock door generator needs the Open Toontown Panda3D fork pinned in
`tools/server/setup_linux.sh`. If you have it installed, export
`TT_SERVER_PY=/path/to/that/python`. Otherwise run
`JOBS=2 bash tools/server/setup_linux.sh` once to create the default
`tools/server/.venv`. No running district is needed.

```bash
DATA=sdmc-out/3ds/toontown3ds/data
TT_TOON_JOBS=2 TT_STREET_JOBS=1 bash tools/pipeline/bake_sd_all.sh --release
.venv/bin/python -I -B tools/release/stage_game.py --check "$DATA"
TT_DETAIL_ZONES="$DATA/zones" .venv/bin/python -I -B tools/pipeline/test_near_detail.py
```

The release command enables both atlas detail options, runs all six
development lanes in sequence and adds the release assets. It then runs
the two checks shown after it, which also work on an existing bake.
`--check` calls the same `validate()` as both package builders and checks
the boot files against
[the release manifest](tools/release/required_paths_v1.txt). The
near-detail test compares all 23 zone files byte for byte with the
reference hashes. The command exits with status 3 if the data set is
complete but those zones differ.

**The 23 zones are reproducible on Linux x86-64.** Two full bakes, one
with AVX-512 and one without, matched each other and the reference
hashes. Panda3D rounds some collision coordinates differently on other
platforms, so bake release zones on Linux. Do not describe a release as
reproducible, or its zones as verified, unless the near-detail test
passes. Before replacing a reference hash, bake twice and review the
zone changes. `tools/pipeline/run_tests.sh` runs the tests that guard this.

| Output | Generators in `tools/pipeline/` |
| --- | --- |
| 37 zone and minimap sets | `bake_street.py` for each playground and street including 20000, with `--separate-boat` for 1000, and `bake_coghq.py --zone all --audio`. Run `bake_boat.py`, `bake_minimap.py` and `bake_knock_doors.py` after the zones. |
| Street and elevator data | `bake_suit_paths.py` writes walk graphs (`.tsp`). `bake_cog_exterior.py --global --zone streets` writes building data (`.tsb`) and signs. `bake_hq_elevators.py --global --zone all` writes elevator data. |
| 539 interiors | `bake_interior.py --all --no-preview` writes 537 playground and street rooms. `bake_interior.py --tutorial --no-preview` adds 20501 and 20502. Run `bake_interior_props.py`, then `ttm_pool.py "$DATA/interiors"`. |
| Cog floors and facilities | `bake_cogbldg.py --resources ref/resources` writes floors 0 through 2. `bake_level.py --level all`, `bake_level_props.py` and `bake_facility_floors.py` supply facility layouts. `bake_factory.py` and `bake_mintoffice.py` also use `--resources ref/resources`. |
| 36 golf layouts | Run `bake_golf.py --resources ref/resources` with all terrain enabled and `bake_golf_physics.py --resources ref/resources` for matching `hole_0` through `hole_35` model and physics pairs. |
| Characters, audio and activities | The Toon, battle and miscellaneous lanes include `bake_toon.py`, `battle_toon_extras.py`, `bake_char.py`, `char_paths_bin.py`, `battle_audio.py` and `bake_audio.py`. Release steps include `bake_toon_hands.py`, `bake_race_town.py` and the extra scenery and minigame models. |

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

## Release testing

The following checks are still owed on physical hardware. Start with an
Old 3DS at 30 fps, then repeat on a New 3DS.

- Install the full CIA on a clean card and with an older data folder present.
  Launch the 3DSX through Homebrew Launcher too. Check both screens and
  sound with DSP firmware installed.
- On two fresh cards, log in together without a token override. Create a
  Toon on each, finish the tutorial and restart. Verify each card keeps
  its own roster. Check reconnect after HOME and sleep.
- With a live district, cross the playground, take a tunnel, finish a street
  battle and clear a multi-floor Cog building. Verify the second floor
  releases the Toon and the victory returns everyone to the street.
- Ride the trolley together with a first-time rider and a returning player.
  Check the gag purchase, jellybeans and quest credit after both return.
  Record frame times, heap, linear memory and VRAM during play and travel.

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
| START | Open the book during ordinary play |
| SELECT | Toggle Debug and Map during ordinary play |
| Hold SELECT and press START | Quit |

### Frame rate

Open **Book > Options & Districts** (page 8) and tap **Frame rate**.
You can also highlight it with the D-Pad and press A. The default is 30 fps.
Choose 60 fps to request a frame every display refresh. The setting is
saved in `sdmc:/3ds/toontown3ds/fps.txt` if writable. A missing or invalid
setting selects 30 on startup. Switching modes leaves server settings alone.

On Old 3DS, 60 fps uses lighter distant scenery, a shorter fog range and
smaller texture upload slices. After two seconds of repeated missed refreshes,
it can reduce distant detail again until your next visit or rate change.
The slider still controls stereoscopic 3D. New 3DS keeps its full detail range
at both rates. The same installed game data works with every setting.

Press SELECT while walking to see measured fps and the target on the bottom
screen. An uninterrupted 60 fps run may read about 59.8. The top line shows
late frames in the last sample. For example, `0/60 late` means all 60 frame
starts met their refresh deadline. Check movement, crowds, stereo and battles
separately. Heavy scenes and loading can miss refreshes. Choose 30 again
for more time per frame and a longer view on Old 3DS.

For a hardware check, play for at least 15 seconds, quit through the book
and copy `sdmc:/3ds/toontown3ds/log.txt` before launching again. Each
ordinary profile report with eligible gameplay samples includes a `pace`
duration in milliseconds, target, submissions, starts, late starts and
longest gap in VBlanks. Divide 1000 times the submissions by the duration
for recorded FPS. Combine counts and durations only for the same target.
The `frames` field counts main loop iterations in a separate CPU sample.
Travel, picker, book, capture and resume windows are excluded from the
gameplay totals. The first eligible sample at a different target replaces
any unreported counts for the old target. Reports arrive about every five
seconds and can omit the final few seconds of a session.
Neither counter can detect every repeated image on the physical display.

For scripted checks, put `only ratecheck` on its own line in the world
autotest file. This toggles by D-Pad and touch, ending at the original rate.
Use `only ratetoggle` for a single change that persists across launches.
Use a test SD card. The first pacing sample can include startup work and
writing screenshots can stall the game, so use `shots off` for timing.

For a repeatable on-device motion check, select a target in the game, then
use the following world autotest file in an offline test session.

```text
only idle,run forward,run + turn right,running jump,walk (B),camera orbit (L),reverse
shots off
```

Afterward remove the autotest file to resume normal play. Run
`python3 tools/perf_test/frame_report.py path/to/log.txt` on the captured log.
Each sample is labeled by the step active at its end. The report separates
startup and target changes. The late count measures frames spanning more
than one display refresh at 60 or more than two at 30.

For a strict check of the 60 fps motion route above, run
`python3 tools/perf_test/frame_report.py --check-60 path/to/log.txt`.
It requires one completed run at 60 with captures off and a measured
sample for each of the seven steps after the startup sample. Each sample
must follow the record of its step and precede the finish record. Any late
start in those windows or additional steps fails the check. Keep crowd
stress in a separate run to measure it independently. This tests the
frame starts recorded in the log. Only a console run measures the device.

To check both street returns in an online test district, start in Toontown
Central with the world autotest file below. Use a test guest.

```text
only travel: map,travel: approach linktunnel_tt_,travel: Loopy Lane,travel: Playground,travel: Punchline Place,travel: focus
shots off
```

Run `python3 tools/perf_test/frame_report.py --check-streets-60 path/to/log.txt`.
The check requires a tunnel arrival on Loopy Lane, a touch return, a tunnel
arrival on Punchline Place and a pad return, in order. It rejects disconnects,
missing steps and any measured late start after the startup sample. Keep the
log from each run separate and remove the autotest file before regular play.

To time both Toontown Central HQ doors from a fresh launch, select 60 fps
and start offline in the playground with these two lines in the world
autotest file.

```text
only ttc_hq:
shots off
```

Use `python3 tools/perf_test/frame_report.py --check-hq-60 path/to/log.txt`.
The route goes in the front, out the back, in the back and out the front.
The check rejects missed starts, missing counters, incomplete crossings
and late traces after the last full sample. For a separate visual check
use `shots on` and decode the six views with `tools/dev/decode_shot.py`.
Remove the autotest file before returning to ordinary play.

For a local emulator stress test with 48 moving simulated peers on each
playground visit, see `tools/perf_test/crowd_travel.py --help`. Use
`--hq --stereo` to include both Loopy Lane HQ doors at full depth.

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
