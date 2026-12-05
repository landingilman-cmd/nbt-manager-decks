# NBT Manager instrument apps

Native NBT Evo instruments for NBT Manager. The four original decks are version
1.0.1. Chassis View starts at version 0.1.0. Each
app has its own executable, app ID and permission declaration.

| App | What it shows | With Manager car data alone |
| --- | --- | --- |
| Drive View | Road speed, engine RPM, oil temperature and gauge boost | Speed, RPM and oil temperature when supplied |
| Sprint Timer | Standstill acceleration timing, saved records and a speed trace | Requires fresh, continuous speed samples |
| Warm-up View | Oil, coolant and transmission temperatures with trends | Oil temperature when supplied |
| Shift View | Engine RPM, road speed and a selectable shift indicator | RPM and speed when supplied |
| [Chassis View](chassis/README.md) | Steering angle, lateral g and a recorded suspension replay | Fresh steering angle and lateral acceleration when supplied |

The display uses mph, psi and degrees Fahrenheit. The shift indicator starts off.
The active-ethanol field in Drive View is unavailable. Missing or stale signals
are shown as unavailable. Each app uses the Manager surface and controller.
Optional status supplies the app title to Manager. Sprint Timer and Shift View
keep records and preferences in their respective app data directories.

## Optional diagnostic readings

Grant Diagnostics in NBT Manager to enable the app's fixed read-only queries.
Manager owns the vehicle connection. Car data works independently.
See the [telemetry guide](telemetry/README.md) for the per-app signals.

Target: NBT Evo, application compatibility ID `nbt_6.5_armv7`, bridge 1.12.
Native cross-builds and synthetic tests cover the submitted programs.
Operation on a physical head unit and availability or cadence of live
vehicle signals still need verification.

## Build and inspect

Use Python 3.10 or later and the [NBTFoundry SDK at the pinned commit](https://github.com/NBTFoundry/sdk/tree/89c062b4fea98e76d3aefef6b1cf338e5a767cff).
With a recursive SDK checkout in `../sdk`, run:

```sh
make -C ../sdk toolchain
python3 runtime/build.py --app DriveView
```

The other target names are `SprintTimer`, `WarmupView`, `ShiftView` and `ChassisView`.
Omit `--app` to build all targets. The output is `build/<target>`.
The Windows cross-build accepts explicit `--sdk` and `--toolchain` paths.
Each app's publisher package description is in `release/<id>.args`.

Run the host view tests with `python3 views/tests/run.py --out build/test`.
They exercise the real embedded artwork, controller actions and missing signals.
The artwork source XML and PNG archives are under `artwork/`; to regenerate
the checked-in sprite banks, run `python3 views/generate_art.py` with Pillow 13.0.0.

## Source and licenses

The instrument code derives from [ID6Apps v0.7.6](https://github.com/inotbarnacle/ID6_apps_prerelease/tree/21004504ec92fe6dfb7b76c4a80a60195cdaf757)
and the four custom instrument layouts. The app code is distributed under
the [MIT license](LICENSE). The SDK and toolchain retain their respective
licenses. [Distribution notices](licenses/) are embedded in each executable.
