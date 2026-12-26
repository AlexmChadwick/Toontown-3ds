# Physical Old 3DS performance capture

1. Use a physical Old 3DS with a test SD card. Record the model, build SHA,
   CIA or 3DSX, data source, audio status and slider position. Back up
   `sdmc:/3ds/toontown3ds/` and move both `autotest` and `autotest_fe` aside.
   The front-end script takes precedence.
2. In **Book > Options & Districts > Frame rate**, save 30 fps for a baseline.
   Quit by holding SELECT and pressing START. Repeat at 60 fps for the
   strict checks. Keep the slider at zero first and test full stereo separately.
3. With the console off, set `online=0` in `server.txt` for motion and Central HQ.
   For streets use `online=1` with a test guest in a private district starting
   in Toontown Central. In the same SD directory create a plain file named
   `autotest` with **one** selection below and `shots off` on the next line.

   | Run | First line |
   | --- | --- |
   | Motion | `only idle,run forward,run + turn right,running jump,walk (B),camera orbit (L),reverse` |
   | Central HQ | `only ttc_hq:` |
   | Streets | `only travel: map,travel: approach linktunnel_tt_,travel: Loopy Lane,travel: Playground,travel: Punchline Place,travel: focus` |

4. Cold launch each run. Leave the controls alone and keep the lid open.
   Allow at least 20 seconds for motion, 45 for both HQ doors or 50 for both
   street returns after entering play. Wait for control to return, then quit
   with SELECT held and START. Power off before removing the SD card.
5. Copy `log.txt` before relaunching. Launch overwrites it. Keep one original
   per run, including failures. Check for `boot: Old 3DS`, the saved target,
   stereo setting and `autotest: finished windows` with totals. From the
   repository root, run the matching command on each copy.

   ```sh
   python3 -I tools/perf_test/frame_report.py motion-30.txt
   python3 -I tools/perf_test/frame_report.py --check-60 motion-60.txt
   python3 -I tools/perf_test/frame_report.py --check-hq-60 hq-60.txt
   python3 -I tools/perf_test/frame_report.py --check-streets-60 streets-60.txt
   ```

6. Record results in [the test log](test-log.md). Separate startup from
   measured FPS, starts, late starts and longest VBlank gap. Strict 60 fps
   runs require zero late starts after startup, including the partial tail.
   Record boot heap limits, peak sampled heap used, minimum free linear and
   VRAM (KiB), peak command usage and skipped models across all windows.
   Note missing crossings, stalls or parser errors. Keep screenshots and
   synthetic crowds in separate runs. Remove the trigger and restore settings.
