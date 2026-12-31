# 3DS performance checks for QA-20261119-1509

| Finding | Commit | Regression check |
| --- | --- | --- |
| 4. Upload and publication before the first frame after a reload | 523aa7f | `reloadedZone` checks both near limits at 60 fps. `run.sh` requires an active `paceUploads()` call before the frame loop. |

## Verification

| Linux check | Result |
| --- | --- |
| Frame loop startup | Passed with the call active and rejected the commented call |
