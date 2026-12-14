# NBT Manager instrument apps

Four native NBT Evo instruments for NBT Manager, local Cockpit preview based
on the 1.0.2 release and the first desktop preview. Each has a
separate executable, app ID, permission declaration and publisher review.

## Try the preview

The [Windows simulator](simulator/README.md) uses the same C++ instruments and
artwork as the native apps. It starts with two minutes of synthetic data.
Use 1–4 to switch apps, the arrow keys to turn, Enter to press, O for Options
and Backspace to go back. Use R to replay a sprint and L to test signal loss.

The new **Cockpit** layout has a full-height dial. In Drive View the needle
shows RPM and the center digits show road speed. The sides show boost and oil
temperature over 30 seconds. If boost is unavailable, the left panel switches
to RPM history and its high for that window. Oil change uses two samples from
the same uninterrupted source at least five seconds apart. Warm-up uses the
oil gauge and two other fluid histories. With oil alone it shows oil at start,
peak and session change. Shift shows the RPM target on the dial in gold.

On the overview, open **Options** to choose **Cockpit** or **Focus** with US or metric units.
Drive View also has **Boost first** in either unit system. Choose **Classic**
to return to the original US dashboard. Each app keeps its own layout separately
from shift targets and timed runs. With no app directory, display choices apply
to the current session. If saving fails, press to retry or go back to cancel.

On a live chart, **Options** freezes a copy of the history. Turn left to move
back through the recording and right to move forward. Each column shows the last
actual sample in its time interval and the source of that sample. Gaps remain
empty. The cursor time counts intervals back from the end of the capture.
Each inspection row shows its own scale. Live history continues recording.
Press to pin a reference. Turn to compare the gold cursor to the white pin.
Differences are hidden if a reading is missing or if its source changed.
Press again to remove the pin. Back or Options returns to the latest chart.
Review history while parked.

| App | What it shows | With Manager car data alone |
| --- | --- | --- |
| Drive View | Live instruments, 30-second boost and RPM traces, and a peak boost snapshot with RPM, road speed and oil temperature | Speed, RPM and oil temperature when supplied |
| Sprint Timer | Estimated 0–60 mph, 0–30 and 30–60 splits, saved records, and a speed trace with crossing markers and the longest sample gap | Requires fresh, continuous speed samples |
| Warm-up View | Two-minute fluid histories on a shared temperature scale and a session summary showing first, current, change and peak for each fluid | Oil temperature when supplied |
| Shift View | Shift lights, RPM above or below the chosen shift point, a 30-second trace and a session high | RPM and speed when supplied |

The default display uses mph, psi and degrees Fahrenheit. Metric uses km/h, bar and
degrees Celsius. Sprint Timer keeps the same 0–60 mph benchmark and splits
across layouts. Its live road speed follows the selected unit.
Turn the controller clockwise
to see more detail and counterclockwise to go back. Back moves up one screen
and returns to Manager from the overview.

- **Drive View.** Inspect 30 seconds of boost, RPM, speed and oil in half-second
  intervals. Turn past the live traces to see the highest boost since launch
  or reset. Each companion reading shows its source and how long before the peak
  it was sampled. A missing or later sample leaves that reading unavailable.
  Press the controller twice on the snapshot to clear the peak, or Back to keep it.
- **Sprint Timer.** Turn to review the latest completed run. Turn again to compare
  the last three results with the best and previous times. The average, spread
  and time differences use displayed hundredths. Cyan shows the latest run.
  If a separate personal-best trace exists, gold shows the best. Both start
  at estimated launch and end at the estimated 60 mph crossing. A negative
  split difference indicates a faster segment. Older time-only records never
  get a fabricated trace. If a save fails, the review offers a retry
  when a storage path is available. Use Sprint Timer on a closed course.
- **Warm-up View.** Inspect two minutes of fluid readings in two-second
  intervals. Turn through history to the session summary. First and peak
  belong to the indicated source for each fluid. If the feed drops out, the
  historical values remain visible and the current value and change clear.
- **Shift View.** Inspect 30 seconds of RPM and road speed together in half-second
  intervals. Press the controller for five presets and a custom
  target from 1,000 to 8,000 RPM in 50-RPM steps. Press to save the highlighted
  setting, or Back to cancel. The indicator defaults to Off. Resetting the session
  high requires choosing Reset in the confirmation screen.

Sprint Timer reads L1–L4 records. If two distinct traces are saved together
it writes an L4 file. Earlier versions cannot read that file. Keep a backup of
original records before any hardware trial. The simulator keeps its settings
and synthetic runs separate from the earlier Windows preview.

Sprint Timer and Shift View keep their records and preferences in their
respective app data directories. Drive and Warm-up session values last until
the app closes.

## Optional diagnostic readings

Grant Diagnostics in NBT Manager to enable the app's fixed read-only queries.
Manager owns the vehicle connection. Car data works independently.
See the [telemetry guide](telemetry/README.md) for the per-app signals.

Target: NBT Evo, application compatibility ID `nbt_6.5_armv7`, bridge 1.12.
Native cross-builds and synthetic tests cover these preview programs.
Operation on a physical head unit and availability or cadence of live
vehicle signals still need verification.

## Build and inspect

Use Python 3.10 or later and the [NBTFoundry SDK at the pinned commit](https://github.com/NBTFoundry/sdk/tree/1220a3807eb0fa82c53528d4518ddf87828a5c02).
With a recursive SDK checkout in `../sdk`, run:

```sh
make -C ../sdk toolchain
python3 runtime/build.py --app DriveView
```

The other target names are `SprintTimer`, `WarmupView` and `ShiftView`.
Omit `--app` to build all four. The output is `build/<target>`.
The Windows cross-build accepts explicit `--sdk` and `--toolchain` paths.
Each app's publisher package description is in `release/<id>.args`.

Run the host view tests with `python3 views/tests/run.py --out build/test`.
They exercise the real embedded artwork, controller actions, session history,
missing signals, and saved values. Run the car-data recovery test with
`python3 telemetry/tests/run_cds.py --sdk ../sdk`. Both host runners accept
`--zig <path-to-zig>` on Windows. Run the collector shutdown regression with
`python3 telemetry/tests/run.py --sdk ../sdk` on a POSIX host.
The artwork source XML and PNG archives are under `artwork/`; to regenerate
the checked-in sprite banks, run `python3 views/generate_art.py` with Pillow 13.0.0.
The same Pillow version is used for `python3 views/generate_digits.py`, which
regenerates the numeral masks used by Focus and Boost first.

## Source and licenses

The instrument code derives from [ID6Apps v0.7.6](https://github.com/inotbarnacle/ID6_apps_prerelease/tree/21004504ec92fe6dfb7b76c4a80a60195cdaf757)
and the four custom instrument layouts. The app code is distributed under
the [MIT license](LICENSE). The SDK and toolchain retain their respective
licenses. [Distribution notices](licenses/) are embedded in each executable.
