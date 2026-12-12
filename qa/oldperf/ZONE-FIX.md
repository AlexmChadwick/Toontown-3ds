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
