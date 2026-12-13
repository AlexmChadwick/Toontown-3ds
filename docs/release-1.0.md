# Toontown 3DS 1.0 release notes

The client version is in `VERSION`. Each installer names its version and
source commit in the `boot: TT3DS-BUILD` line of
`sdmc:/3ds/toontown3ds/log.txt`. Measured results are in
[test-log.md](test-log.md). Install steps are in the README section
"Install on a 3DS".

## 1.0.2

Not yet packaged. Fixes QA-20261119-587 against the held 1.0 build
(release/1.0 at 6a1fec0):

- MiniGolf: every one of the 36 GolfGlobals.HoleInfo holes ships its own
  `golf/hole_<id>.ttm` and `golf/hole_<id>.gph`. The previous installer had
  only the 18 terrain models under names the client never requested, so no
  hole loaded.
- Bossbot Country Club: the three hedge maze rooms ship their `.tmz`
  descriptors, 7 section models and 4 hedge models, and the 45 floors that
  use them carry the maze collision. Before, the maze stayed inactive on 45
  of the 54 floor layouts.
- Staging refuses an installer without those files, with any stale golf name
  or with a floor baked before the maze split. It also refuses golf physics,
  maze descriptors and floor collision the client would not load, and floors
  whose rooms differ from the pinned country club layouts.
- The executable carries `TT3DS-BUILD <version> <commit>`. The TMD title
  version comes from `VERSION`, and packaging checks it and the build id.
- README: removed the obsolete Phase 1 status and documented the QR and
  checked download installs and the full data recipe.

## Earlier 1.0 installers (held)

The installer with SHA-256
`552c4782c32f32b24c447b4d0bee57e66966e569b178c393eac83541c4c1761e`
(1267348416 bytes) and the earlier
`49b2a85712badb62f99fdc1e21dce18e9d7f9329d69daec25acea0a31b99c7b0` carry TMD
version 0 and no build id. QA-20261119-587 found the first one lacks the
MiniGolf and Country Club maze data above. Neither is a release target.

## Known issues

- Not yet measured on hardware: installation on a real console, frame
  pacing, audio quality, HOME Close during a read, sustained play on slower
  storage and live crossplay. All numbers so far come from Azahar and host
  tests.
- In Azahar on Old 3DS, travel still drops frames on the loading cover and
  on arrival (lows of 25 to 28 fps, worst cover frame about 96 ms). The
  developer 3DSX on older SD data had a low of 15 fps.
- FBI's QR install checks nothing: it does not verify the server
  certificate, even over HTTPS, and never compares the download with the
  published SHA-256. The checked install is the README's download and SHA-256
  comparison on a computer followed by installing from the SD card.
- The stock server does not create estates, the catalog, mail or
  accessories, and spawns no fishing spots (fishing is practice mode).
- The MiniGolf and Country Club maze data in 1.0.2 is verified by host and
  staging tests only. A full course and maze run in Azahar is still owed.
