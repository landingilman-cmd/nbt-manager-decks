"""Compile and exercise the four release views with their actual embedded artwork."""
import argparse
import concurrent.futures
import json
from pathlib import Path
import platform
import subprocess
import tempfile


NAMES = ("DriveView", "SprintTimer", "WarmupView", "ShiftView")
VIEWS = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zig", help="Path to a Zig host compiler (uses cc/c++ when omitted)")
    parser.add_argument("--out", type=Path, required=True, help="Parent directory for a fresh isolated test run")
    args = parser.parse_args()
    cc = [args.zig, "cc"] if args.zig else ["cc"]
    cxx = [args.zig, "c++"] if args.zig else ["c++"]
    args.out.mkdir(parents=True, exist_ok=True)
    run = Path(tempfile.mkdtemp(prefix="view-tests-", dir=args.out)).resolve()
    telemetry = VIEWS.parent / "telemetry"
    sources = [VIEWS / "view.cpp", VIEWS / "original/launch_timer.c", VIEWS / "tests/view_test.cpp",
               telemetry / "decoder.c", telemetry / "store.c"]
    shared_count = len(sources)
    sources.extend(VIEWS / "assets" / (name+".cpp") for name in NAMES)

    def compile_file(path):
        is_cpp = path.suffix == ".cpp"
        command = [*cxx, "-std=c++11", "-fno-rtti", "-fno-exceptions"] if is_cpp else cc
        obj = run / (path.name + ".o")
        subprocess.run([*command, "-O2", "-Wall", "-Wextra", "-c", path, "-o", obj], check=True)
        return obj

    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
        objects = list(pool.map(compile_file, sources))
    for i,name in enumerate(NAMES):
        app_dir = run / name
        app_dir.mkdir()
        exe = run / (name+".exe" if platform.system()=="Windows" else name+"-test")
        subprocess.run([*cc, *objects[:shared_count], objects[shared_count+i], "-o", exe], check=True)
        subprocess.run([exe, str(i), app_dir], check=True)
    (run/"results.json").write_text(json.dumps({"host": platform.platform(), "views": list(NAMES),
        "screens": sorted(str(p.relative_to(run)) for p in run.rglob("*.ppm")), "passed": True},indent=2)+"\n")
    print(run)


if __name__ == "__main__":
    main()
