# NBT Manager instrument apps

Four native NBT Evo instruments for NBT Manager, 1.0.2 candidate. Each has a
separate executable, app ID, permission declaration and publisher review.

| App | What it shows | With Manager car data alone |
| --- | --- | --- |
| Drive View | Live instruments, 30-second boost and RPM traces, and a peak boost snapshot with RPM, road speed and oil temperature | Speed, RPM and oil temperature when supplied |
| Sprint Timer | Estimated 0–60 mph, 0–30 and 30–60 splits, saved records, and a speed trace with crossing markers and the longest sample gap | Requires fresh, continuous speed samples |
| Warm-up View | Two-minute fluid histories on a shared temperature scale and a session summary showing first, current, change and peak for each fluid | Oil temperature when supplied |
| Shift View | Shift lights, RPM above or below the chosen shift point, a 30-second trace and a session high | RPM and speed when supplied |

The display uses mph, psi and degrees Fahrenheit. Turn the controller clockwise
to see more detail and counterclockwise to go back. Back moves up one screen
and returns to Manager from the overview.

- **Drive View.** Turn past the live traces to see the highest boost since launch
  or reset. Each companion reading shows its source and how long before the peak
  it was sampled. A missing or later sample leaves that reading unavailable.
  Press the controller twice on the snapshot to clear the peak, or Back to keep it.
- **Sprint Timer.** Turn to review the latest completed run. The gold markers show
  the estimated 30 and 60 mph crossings. The time axis begins at the last
  standstill sample. The trace, splits and times reopen together. Records from
  older versions retain their times. If a save fails, the review offers a retry
  when a storage path is available. Use Sprint Timer on a closed course.
- **Warm-up View.** Turn through history to the session summary. First and peak
  belong to the indicated source for each fluid. If the feed drops out, the
  historical values remain visible and the current value and change clear.
- **Shift View.** Press the controller or Options for five presets and a custom
  target from 1,000 to 8,000 RPM in 50-RPM steps. Press to save the highlighted
  setting, or Back to cancel. The indicator defaults to Off. Resetting the session
  high requires choosing Reset in the confirmation screen.

Sprint Timer and Shift View keep their records and preferences in their
respective app data directories. Drive and Warm-up session values last until
the app closes.

## Optional diagnostic readings

Grant Diagnostics in NBT Manager to enable the app's fixed read-only queries.
Manager owns the vehicle connection. Car data works independently.
See the [telemetry guide](telemetry/README.md) for the per-app signals.

Target: NBT Evo, application compatibility ID `nbt_6.5_armv7`, bridge 1.12.
Native cross-builds and synthetic tests cover the submitted programs.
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
missing signals, and saved values. Run the collector shutdown regression with
`python3 telemetry/tests/run.py --sdk ../sdk` on a POSIX host.
The artwork source XML and PNG archives are under `artwork/`; to regenerate
the checked-in sprite banks, run `python3 views/generate_art.py` with Pillow 13.0.0.

## Source and licenses

The instrument code derives from [ID6Apps v0.7.6](https://github.com/inotbarnacle/ID6_apps_prerelease/tree/21004504ec92fe6dfb7b76c4a80a60195cdaf757)
and the four custom instrument layouts. The app code is distributed under
the [MIT license](LICENSE). The SDK and toolchain retain their respective
licenses. [Distribution notices](licenses/) are embedded in each executable.
