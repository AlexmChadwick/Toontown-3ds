# Playground return, Round 5

Stock `toontown/toonbase/ToontownGlobals.py` names Loopy Lane 2200 and
Punchline Place 2300. `HoodHierarchy` puts both in TTC. `hood/ZoneUtil.py`
rounds down to thousands after canonicalizing Welcome Valley in
`getCanonicalHoodId`. The previous arithmetic already gave 2000 for both
ordinary branches. No evidence yet that it caused the reported 4000.

The Map tab and book both used the hood saved by the last draw as a travel
destination. Playground now sends a separate action. Main resolves it from
the live place, logs `map: playground from ... -> ...`, and drops it if
already in a playground. This prevents stale draw state choosing a different
hood. `hoodOf` also canonicalizes the Welcome Valley range, retaining zero
as the unloaded place sentinel. Explicit hood buttons still request their
selected id with access checks. Go Home still calls the estate manager.
Tunnel travel uses DNA targets, not the hood of the starting street.

`tools/perf_test/hood.cpp` checks all 17 branches, 100 cell and 100 interior
suffixes each, plus tutorial, unloaded and Welcome Valley boundaries.
Host check returned 0. To distinguish a row tap from a Playground action,
repeat via touch and D-pad from 2200 and 2300 in both maps. Compare the
new log, `transition: teleport out start` and `place: zone` for 2000.
Hardware trace and confirmation of the original cause are outstanding.

## Round 6: actual transition and Map tab replay

With the full SD bake and the lane build lock, run
`TT_HOST=127.0.0.1 TT_OFFLINE=1 AUTOTEST_ONLY=travel: bash tools/dev/azahar_test.sh "$PWD/toontown3ds.3dsx" 112 OUT`
then `python3 -I tools/perf_test/travel.py OUT/log.txt`.
The script stands four units from each named anchor, runs forward, then
releases the pad through the whole movie. It does not set a destination.

Old Azahar `r6-travel` loaded 2226 through the TTC tunnel, then block 42
through its front door. Back exit 1 landed on Loopy Lane at (-383.5, 94).
Entering at the back and leaving at the front gave (-386.5, 64).
Both outside shots show storefronts across the street. No extra load.
Touching Playground from 2200 returned to 2000. The second tunnel led to
2301. Down, Down, A activated id 100 there and also returned to 2000.
Both return shots show the gazebo. The interior place label was blank.
This covers the offline Map tab, not the book, online doors or a console.

## Round 7 repeat

The [Old travel log](r7-travel.txt) starts with the test checkout
`88f349a`. The package is unchanged from `b468f73` (3DSX SHA-256
`111a994e7d0e5319f625bb089040cdd50ad47d7268d72466cd383d16d6a769a5`).
The same script completed all eight arrivals with the same endpoints.
Both TTC loads logged 2745 ms to playable. The longest single frame
during a place load was 1738.02 ms returning to Loopy through the
back door. These pauses are visible in the log even with the loading
screen up. The blank interior title is still present. The generated
zone title for 2742 points to an empty string.

## 2026-12-12: interior location field

`placeTitle` used the presence of a building record as evidence of a
localized title. It now falls through to the existing street or hood
lookup when that string is empty. The host hood fixture checks named
and unnamed interiors against the generated tables. Add `--titles` to
the travel check to require that both 2742 arrivals have the same
nonblank Map label as the preceding Loopy Lane street capture. The
round 7 PNGs fail this check on the first interior.
