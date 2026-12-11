# NBT Manager instrument apps

Four native NBT Evo instruments for NBT Manager, 1.0.2 candidate. Each has a
separate executable, app ID, permission declaration and publisher review.

| App | What it shows | With Manager car data alone |
| --- | --- | --- |
| Drive View | Road speed, RPM, oil temperature, live and peak boost, and 30-second boost and RPM traces | Speed, RPM and oil temperature when supplied |
| Sprint Timer | Estimated 0–60 mph timing, saved records, and a latest-run review with the 0–30 split, speed trace and longest sample gap | Requires fresh, continuous speed samples |
| Warm-up View | Oil, coolant and transmission temperatures, short trends and two-minute histories on a shared scale | Oil temperature when supplied |
| Shift View | Engine RPM, road speed, shift lights and a 30-second RPM trace with the selected shift point | RPM and speed when supplied |

The display uses mph, psi and degrees Fahrenheit. The shift indicator starts off.
Missing or stale readings show an unavailable state. Turn the iDrive controller
to switch between the overview and the second screen. Press Back to return to
the overview. On Drive View’s trace screen, press the controller to reset peak
boost. In Shift View, press the controller or Options to set a shift point or
reset the session high.
Optional status supplies the app title to Manager. Sprint Timer and Shift View
keep records and preferences in their respective app data directories. Sprint
Timer keeps the detailed review for the current app session and restores the
saved 0–60 mph times after reopening. Use Sprint Timer on a closed course.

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
