"""Build and exercise collector shutdown on a host with the pinned SDK completion implementation."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, default=Path(os.environ.get("NBT_SDK_DIR", ROOT.parent / "sdk")))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="deck-shutdown-test-") as temp:
        out = Path(temp)
        objects = []
        for name in ("decoder", "store"):
            obj = out / (name + ".o")
            subprocess.run(["cc", "-O2", "-c", ROOT / "telemetry" / (name + ".c"), "-o", obj], check=True)
            objects.append(obj)
        exe = out / "shutdown-test"
        subprocess.run(["c++", "-std=c++11", "-O2", "-Wall", "-Wextra", "-pthread",
                        "-I" + str(args.sdk / "include"), ROOT / "telemetry/tests/shutdown_test.cpp",
                        args.sdk / "src/completion.cpp", *objects, "-o", exe], check=True)
        subprocess.run([exe], check=True, timeout=10)


if __name__ == "__main__":
    main()
