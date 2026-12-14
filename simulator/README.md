# iDrive Lab for Windows

Open **iDrive Simulator.exe**. All four instruments share the same synthetic
drive, with two minutes of data already available. The simulator draws the
actual 1280 × 480 app views and artwork. It runs offline without a vehicle,
adapter or NBT software. The green **SIMULATED** badge remains visible even
in full screen. Click the tabs, key labels or switches to operate the simulator
with a mouse.

## Try the new instruments

1. Press **Space** to freeze the drive. Press **V** to compare Cockpit and
   Focus on exactly the same sample. Press **V** again to switch back.
2. Press **C** for car data only. Speed, engine RPM and oil temperature remain
   available. Boost, coolant and transmission temperature require diagnostics
   and clear. Press **C** again for all signals.
3. Press **Space** to resume. Press **Right** for live history and **O** to
   inspect it. Move left, press **Enter** to pin a sample, then move again
   to compare values. Press **Backspace** to resume the chart.
4. Press **2** for a simulated sprint. Once the run finishes, press **R** for
   a slower run. Press **Right** to see both traces on the same axes, then
   **Right** again to compare the results.

## Controls

| Key | Action |
| --- | --- |
| 1 / 2 / 3 / 4 | Drive View, Sprint Timer, Warm-up View, Shift View |
| Arrows or mouse wheel | Turn the controller |
| Enter | Press the controller. In Shift View this opens target settings. |
| Backspace or right-click | Back one level |
| F11 or double-click the dashboard | Toggle borderless full screen on the current monitor. The instruments keep their native proportions. |
| Esc | Restore the previous window or go back one level when windowed |
| V | Temporarily compare Cockpit and Focus using the current units |
| O | Open display settings from the overview, or inspect a live history |
| C | Switch between all signals and car data only |
| Space | Pause or resume the entire drive |
| L | Drop or restore simulated signals. Allow a few seconds for readings to age out. |
| R | Start another 0–60 run, restore signals and resume the simulation |

Changing sources interrupts an active sprint. Use **R** to start over with
the selected source. While paused, dropping the feed stops updates but the
clock must resume before the sample ages change.

## Preferences

Press **O** on an overview to leave a temporary comparison and open the saved
layout. Use the arrows and **Enter** to choose Cockpit or Focus in US or
metric units, or Classic in US units. Drive View also has Boost first in
either unit system. Each app saves its own choice. Sprint timing remains
0–60 mph.

Preferences and synthetic records are kept in
`%LOCALAPPDATA%\iDrive Lab`. They are separate from the vehicle apps and
the previous simulator.
Closing the window ends the session. Real signal timing and physical
head-unit behavior still require hardware verification.

## Build and check

From the repository root, use Python 3.10+ and Zig 0.14.1 on Windows.

```powershell
python simulator/build.py --zig zig --out build/simulator
```

The build runs a headless test with a fresh temporary settings folder. It
checks all layout choices, transient comparisons, record and target persistence,
controller navigation, signal changes, replay and full-screen switching in
an invisible test window. Add `--snapshots` for 16 bitmap previews
in the output directory. The executable's standalone `--self-test` runs in
memory and returns zero on success. Use `--licenses` with redirected output
to read the embedded notices.
