# 3DS performance checks for QA-20261119-1509

| Finding | Commit | Regression check |
| --- | --- | --- |
| 1. Missing visible mesh under memory pressure | 9e0c42f | `coverageOverlap` checks a 64-byte mesh, its 40-byte replacement and a missing 50-byte mesh with 30 bytes free. It checks both memory limits, GPU retirement, background fill and retry. |
| 2. Checklist format | 259768b | `check_docs.sh` checks the two tables for stray prose. |
| 3. Blocking upload time | fd3d214 | `blockingAllowance` checks consecutive passes and the remaining frame budget on both models at both rates. |
| 4. Upload and publication before the first frame after a reload | 523aa7f | `reloadedZone` checks both near limits at 60 fps. `run.sh` requires an active `paceUploads()` call before the frame loop. |
| 5. Upload budgets | eac5adb | Both models share 3 ms between fences at 60 fps. Old shares 8 ms at 30 fps. New at 30 fps gets 8 ms per update. Blocking loads get a separate 8 ms per pass. |

## Verification

| Linux check | Result |
| --- | --- |
| ARM 3DSX and CIA, memory calls and CIA profile | Passed. No compiler warnings in `source/`. Toolchain warnings are listed in `docs/test-log.md`. |
| ASan and UBSan fence tests | Passed. Rejected all seven independent changes to the streaming rules. |
| Host performance and retention suites | Passed, including the generated factory fixtures |
| Zone files and view sweep | All 37 zones passed. No budget overrun in 14,400 frames. |
| Camera, pad navigation, platform and Groups | Passed |
| Frame loop startup | Passed with the call active and rejected the commented call |
| Checklist format | Rejected both extraneous paragraphs independently |
| Upload rules in `AGENTS.md`, `zone.h` and this checklist | Rejected incorrect budgets in all six cases |
