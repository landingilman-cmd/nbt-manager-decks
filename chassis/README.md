# Chassis View 0.1.0

Chassis View runs as an NBT Manager app on NBT Evo. Its native 1280 × 480 instrument face uses a lavender background, black header, purple indicators and an F36 side profile. It starts in **Live telemetry**. The iDrive knob is optional during a drive.

## What the live screen reads

| Instrument | Data path | Behavior on this build |
| --- | --- | --- |
| Steering wheel angle | Manager Car Data → `driving.steeringWheel` → `steeringWheel.angle` | Signed degrees from a fresh sample with `error = 0`. The rim rotates. |
| Lateral acceleration | Manager Car Data → `driving.acceleration` → `acceleration.lateral` | Divides the signed value in m/s² by 9.80665 to display g. The meter spans ±2 g. The numeric display can exceed that scale. |
| Left-front / left-rear suspension travel | No verified F36 height channel in the Manager property list | Both values show **Unavailable**. The car stays at a neutral illustrative position in live mode. |

Steering and lateral acceleration have documented NBT data formats. Publication, units, left/right signs and usable update cadence still need confirmation on each vehicle. In live mode, positive moves the indicator left on the drawing. The values preserve the sign received from the car. In the reference material, neighboring BMW control-unit variants expose calibrated height, sensor validity and raw voltage separately. The exact F36 ECU variant, calibrated channels and measured update rate need establishing before adding height reads. [NBT Manager property catalog](https://github.com/NBTFoundry/manager/blob/bd39b74dc6d46f2eaebc7c1489d52c39707130f9/docs/car-data-properties.tsv) · [NBTFoundry Gauges source conventions](https://github.com/NBTFoundry/nf-gauges/blob/738972cf484f8bf1fea906a7f5875ebec5d24872/src/sources.cpp)

The app requests two read-only properties. Manager negotiates access. It checks for new sequences at most every 40 ms and clears each indicator independently after 750 ms without a new observation. The bridge supplies change notifications without sensor acquisition timestamps. A wheel held still can therefore age out. A fresh zero remains a valid measurement. Malformed, flagged or implausible values clear the affected instrument.

## Running in NBT Manager

Chassis View targets NBT Evo, Manager bridge **1.12** or later. Launch it from the app menu and grant **Car Data** to enable the two live topics. The footer shows the grant state and counts fresh channels. The required capabilities are the display and controller. Optional status supplies the title in Manager. The recorded drive works without a Car Data grant.

## First F36 check

In Live telemetry, turn the steering wheel a little each way while parked, then return it to center. Check the sign and direction. For lateral g, review a normal corner from a passenger's seat or inspect the app log once parked. Straight-line or stationary readings establish an approximate zero. A sign change through opposite turns is stronger evidence than a single displayed number.

Every 30 seconds and at a normal exit, the Manager app log records how many new observations passed validation, the first-to-last time span and the range for each live channel. A log with no fresh observations leaves availability unresolved. The log counts only live CDS data, including when replay is on screen. For ride heights, the next useful evidence is an ISTA current-values recording from the installed module showing both left-side channels, their units and their response to suspension movement. Travel relative to ride height also requires a static reference for the installed suspension.

## Recorded drive

Press the knob to play 15 seconds from a 1963 Corvette Grand Sport at Laguna Seca. The header identifies the recording. The F36 illustration shows amplified left-front and left-rear travel over stationary wheels. Push to pause or resume, turn the knob to seek one second per detent, and press Back to return to live telemetry. Back in live mode returns to Manager. [Recording and license](https://purl.stanford.edu/tt103jr6546) · [ODC-By 1.0](https://opendatacommons.org/licenses/by/1-0/)

## Build and test

Use the repository's pinned SDK and NBT toolchain 1.2.0. From the repository root, run `python runtime/build.py --app ChassisView`. The output is `build/ChassisView`, with the loader, exported entry point and executable digest checked by the builder. The package description is `release/chassis-view.args`.

Run `python chassis/tests/run.py --sdk ../sdk --out build/chassis-test` with a C++11 host compiler and Pillow, or supply `--zig <executable>`. This exercises live decoding, freshness and error handling, controller and replay transitions, and both 1280 × 480 framebuffers. The checked-in artwork bank builds without Python graphics packages. To regenerate the artwork, use Pillow 13.0.0 and resvg-py 0.5.0 with `python chassis/art/generate.py`.
