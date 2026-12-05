"""Compile the host regressions and capture the native 1280x480 screens.

Requires Python 3.10+, Pillow, the pinned SDK headers, and a host C++11 compiler
or --zig. Screenshots go to --out. Test binaries are temporary.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

from PIL import Image


TESTS = Path(__file__).resolve().parent
CHASSIS = TESTS.parent


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--sdk", type=Path, required=True, help="SDK checkout or its include directory")
    ap.add_argument("--zig", type=Path, help="Optional host Zig executable")
    ap.add_argument("--out", type=Path, required=True, help="Output directory for the two PNGs")
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    headers = args.sdk / "include" if (args.sdk / "include").is_dir() else args.sdk
    if not (headers / "nbt/app/car_data.hpp").is_file():
        ap.error("The SDK include path must contain nbt/app/car_data.hpp.")
    compiler = [str(args.zig.resolve()), "c++"] if args.zig else ["c++"]
    options = ["-std=c++11", "-fno-exceptions", "-fno-rtti", "-O2", "-UNDEBUG", "-Wall", "-Wextra"]
    suffix = ".exe" if os.name == "nt" else ""
    with tempfile.TemporaryDirectory(prefix="chassis-tests-") as tmp:
        stage = Path(tmp)
        cds = stage / ("test_cds" + suffix)
        screen = stage / ("test_screen" + suffix)
        subprocess.run([*compiler, *options, "-isystem", headers, CHASSIS / "cds.cpp",
                        TESTS / "test_cds.cpp", "-o", cds], check=True)
        subprocess.run([cds], check=True)
        subprocess.run([*compiler, *options, CHASSIS / "screen.cpp", CHASSIS / "art/bank.cpp",
                        TESTS / "test_screen.cpp", "-o", screen], check=True)
        frames = [stage / (name + ".ppm") for name in ("chassis-live", "chassis-replay")]
        subprocess.run([screen, *frames], check=True)
        for src in frames:
            with Image.open(src) as image:
                if image.size != (1280, 480) or image.mode != "RGB":
                    raise ValueError(f"Unexpected native framebuffer format: {image.size}, {image.mode}")
                image.save(args.out / src.with_suffix(".png").name)
    print(f"Host tests passed. Native screen captures are in {args.out.resolve()}.")


if __name__ == "__main__":
    main()
