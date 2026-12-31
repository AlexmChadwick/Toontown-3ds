# 3DS performance checks for QA-20261119-1509

| Finding | Commit | Regression check |
| --- | --- | --- |
| 2. Checklist format | 259768b | `check_docs.sh` checks the two tables for stray prose. |
| 3. Blocking upload time | fd3d214 | `blockingAllowance` checks consecutive passes and the remaining frame budget on both models at both rates. |
| 4. Upload and publication before the first frame after a reload | 523aa7f | `reloadedZone` checks both near limits at 60 fps. `run.sh` requires an active `paceUploads()` call before the frame loop. |
| 5. Upload budgets | Pending | Both models share 3 ms between fences at 60 fps. Old shares 8 ms at 30 fps. New at 30 fps gets 8 ms per update. Blocking loads get a separate 8 ms per pass. |

## Verification

| Linux check | Result |
| --- | --- |
| Frame loop startup | Passed with the call active and rejected the commented call |
| Checklist format | Rejected both extraneous paragraphs independently |
