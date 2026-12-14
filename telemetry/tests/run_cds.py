"""Exercise the car-data reader against the SDK interface with a simulated feed."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

TELEMETRY = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, default=Path(os.environ.get("NBT_SDK_DIR", TELEMETRY.parents[1] / "sdk")))
    parser.add_argument("--zig", help="Zig executable to use in place of cc/c++")
    args = parser.parse_args()
    cc = [args.zig, "cc"] if args.zig else ["cc"]
    cxx = [args.zig, "c++"] if args.zig else ["c++"]
    with tempfile.TemporaryDirectory(prefix="deck-cds-") as temp:
        out = Path(temp)
        objects = []
        for src in ("decoder.c", "store.c", "cds.cpp", "tests/cds_test.cpp"):
            obj = out / (Path(src).stem + ".o")
            command = [*cxx, "-std=c++11", "-fno-rtti", "-fno-exceptions"] if src.endswith(".cpp") else cc
            subprocess.run([*command, "-O2", "-Wall", "-Wextra", "-isystem", args.sdk / "include",
                            "-c", TELEMETRY / src, "-o", obj], check=True)
            objects.append(obj)
        exe = out / ("cds-test.exe" if os.name == "nt" else "cds-test")
        subprocess.run([*cc, *objects, "-o", exe], check=True)
        subprocess.run([exe], check=True, timeout=10)
        print("Car-data recovery tests passed")


if __name__ == "__main__":
    main()
