"""Build one standalone Windows simulator with the four embedded iDrive views."""
import argparse
import concurrent.futures
from pathlib import Path
import struct
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
APPS = ("DriveView", "SprintTimer", "WarmupView", "ShiftView")


def icon_resource(zig, tmp):
    # A Windows ICO can contain the original 256 px PNG without transcoding.
    png = (ROOT / "release/icons/drive-view.png").read_bytes()
    if struct.unpack(">II", png[16:24]) != (256, 256):
        raise ValueError("Drive View launcher artwork must be 256 x 256")
    icon = tmp / "app.ico"
    icon.write_bytes(struct.pack("<HHHBBBBHHII", 0, 1, 1, 0, 0, 0, 0, 1, 32, len(png), 22) + png)
    script = tmp / "app.rc"
    script.write_text(f'1 ICON "{icon.as_posix()}"\n', encoding="utf-8")
    result = tmp / "app.res"
    subprocess.run([zig, "rc", "--", script, result], check=True)
    return result


def build(zig, tmp, exe):
    # Retain the same attribution material as the native builds.
    files = [ROOT / "LICENSE", *sorted((ROOT / "licenses").glob("*")),
             ROOT / "telemetry/LICENSE-ID6Apps", ROOT / "release/icons/ICON-LICENSE.md"]
    notices = b"\n\n".join(path.read_bytes() for path in files)
    license_src = tmp / "licenses.c"
    license_src.write_text("const char simulator_licenses[] = {" +
                           ",".join(map(str, notices)) + ",0};\n", encoding="ascii")

    sources = [ROOT / "simulator/main.cpp", ROOT / "views/view.cpp",
               ROOT / "views/original/launch_timer.c", ROOT / "telemetry/decoder.c", license_src]
    sources.extend(ROOT / "views/assets" / f"{app}.cpp" for app in APPS)

    def compile_file(path):
        cpp = path.suffix == ".cpp"
        flags = ["c++", "-std=c++11", "-fno-exceptions", "-fno-rtti"] if cpp else ["cc"]
        if path.stem in APPS:
            flags += [f"-Ddeck_art_data={path.stem}_data", f"-Ddeck_art_size={path.stem}_size"]
        obj = tmp / (path.name + ".o")
        subprocess.run([zig, *flags, "-DDECK_SIMULATOR", "-O2", "-Wall", "-Wextra",
                        "-ffunction-sections", "-fdata-sections", "-c", path, "-o", obj], check=True)
        return obj

    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
        objects = list(pool.map(compile_file, sources))
    objects.append(icon_resource(zig, tmp))
    subprocess.run([zig, "cc", *objects, "-Wl,--subsystem,windows", "-luser32", "-lgdi32", "-lshell32",
                    "-Wl,--gc-sections", "-s", "-o", exe], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zig", default="zig", help="Zig 0.14.1 executable")
    parser.add_argument("--out", type=Path, default=ROOT / "build/simulator")
    parser.add_argument("--snapshots", action="store_true", help="Also save test frames in --out")
    args = parser.parse_args()
    output = args.out.resolve()
    output.mkdir(parents=True, exist_ok=True)
    exe = output / "iDrive Simulator.exe"
    with tempfile.TemporaryDirectory(dir=output) as tmp:
        build(args.zig, Path(tmp), exe)
        subprocess.run([exe, "--self-test", "--scratch", Path(tmp) / "test-settings",
                        *(["--snapshots", output] if args.snapshots else [])], check=True, timeout=30)
    print("Four-view simulator self-test passed:", exe)


if __name__ == "__main__":
    main()
