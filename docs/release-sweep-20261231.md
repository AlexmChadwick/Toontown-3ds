# 3DS release sweep, December 31, 2026

Each regression failed before its fix and passed afterward.

| Defect | Commit | Regression |
| --- | --- | --- |
| Complete-looking installers could lack tutorial rooms, pooled textures, street Cog paths or building floors. | `ac26d940` | `tools/release/test_stage_game.py` runs `test_tutorial_rooms_cannot_be_replaced_by_unrelated_rooms`, `test_pooled_tutorial_room` and `test_critical_cog_files`. |
| Fresh installs shared a login and could disconnect each other. | `09761dad` | `tools/perf_test/config.cpp` checks separate cards, restart, damaged guest data, offline use and explicit tokens. |
| A first-time trolley rider could submit purchases to another player's manager. | `be11b018` | `trolleyPurchase` in `tools/perf_test/interop.cpp` checks the shop event and both outbound messages with overlapping rosters. |
| A deleted interior elevator kept the Toon seated on the next floor. | `c3b19cc3` | `tools/perf_test/cog_floor.cpp` checks seat release and one new entrance placement through events and polling. |
| New SD packages overrode the built-in server with a sample LAN address. | `d23823af` | `test_sd_package_defaults` in `tools/release/test_stage_game.py` checks fresh and existing settings. |

Linux test support in `9dea22c3` lets GNU ld discard unused data in
`battle_hit`. GCC 14 previously stopped at link time before reaching
the new tests in `tools/perf_test/round_host.sh`. All 45 checks passed.

See the [test log](test-log.md) and [hardware checks still owed](../README.md#release-testing).
