"""Cross-build native NBT Manager apps with the pinned SDK and QNX target.

Run with Python 3.10+. Uses the release toolchain’s target.mk flags and the
official SDK source library inventory without requiring MSYS or a QNX SDP.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SDK_REV = "89c062b4fea98e76d3aefef6b1cf338e5a767cff"
PROGRAMS = ("DriveView", "SprintTimer", "WarmupView", "ShiftView", "ChassisView")
KH = {"EGL-Registry":"00de6df1cc738a7a9e138680273363cde5345123",
      "OpenGL-Registry":"6af574a14089ccfee87efe230ebcdd8742859813"}


def run(args, **kw):
    return subprocess.run([str(a) for a in args], check=True, **kw)


def git_revision(repo):
    return run(["git", "-C", repo, "rev-parse", "HEAD"], capture_output=True,
               text=True).stdout.strip()


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def flags(qnx):
    """Expand the small nonconditional variable table released in target.mk."""
    variables = {"NBT_QNX": [str(qnx.resolve())]}
    raw = (qnx / "target.mk").read_text().replace("\\\n", " ")
    for line in raw.splitlines():
        match = re.match(r"^(NBT_QNX_\w+)\s*:?=\s*(.*)", line)
        if not match:
            continue
        out = []
        for arg in shlex.split(match[2]):
            full = re.fullmatch(r"\$\((\w+)\)", arg)
            if full:
                out.extend(variables[full[1]])
            else:
                out.append(arg.replace("$(NBT_QNX)", str(qnx)))
        variables[match[1]] = out
    return variables


class CrossBuild:
    def __init__(self, sdk, tc, build_dir):
        self.sdk = sdk.resolve()
        self.tc = tc.resolve()
        self.tbin = self.tc / "bin"
        self.out = build_dir.resolve()
        self.out.mkdir(parents=True, exist_ok=True)
        self.obj = self.out / "obj"
        self.obj.mkdir(exist_ok=True)
        self.qnx = self.tc / "armv7a-nbt" / "qnx"
        self.flags = flags(self.qnx)
        version_file = (self.tc / "VERSION").read_text().splitlines()
        if version_file[0] != "nbt-toolchain 1.2.0" or git_revision(self.sdk) != SDK_REV:
            raise SystemExit("Requires the pinned NBT SDK and the NBT toolchain 1.2.0.")
        for repo, rev in KH.items():
            if git_revision(self.sdk / "third_party" / repo) != rev:
                raise SystemExit("Initialize pinned Khronos submodules in the SDK checkout.")
        self.includes = [self.sdk / "include", self.sdk / "src",
                         self.sdk / "third_party/OpenGL-Registry/api", self.sdk / "third_party/EGL-Registry/api",
                         ROOT / "telemetry", ROOT / "views"]

    def tool(self, name):
        return self.tbin / (name + (".exe" if os.name == "nt" else ""))

    def compile(self, job):
        source, obj, defines = job
        obj.parent.mkdir(parents=True, exist_ok=True)
        cxx = source.suffix != ".c"
        opts = self.flags["NBT_QNX_CXXFLAGS" if cxx else "NBT_QNX_CFLAGS"].copy()
        opts += ["-std=c++11", "-fno-exceptions", "-fno-rtti"] if cxx else ["-std=gnu11"]
        opts += ["-O2", "-Wall", "-Wextra", "-Wno-unused-parameter", "-fdata-sections",
                 "-ffunction-sections", "-DEGL_NO_PLATFORM_SPECIFIC_TYPES"]
        opts += ["-I" + str(p) for p in self.includes]
        opts += ["-D" + d for d in defines]
        run([self.tool("clang++" if cxx else "clang"), *opts, "-c", source, "-o", obj])
        return obj

    def build_jobs(self, jobs):
        with concurrent.futures.ThreadPoolExecutor(max_workers=min(6, os.cpu_count() or 1)) as pool:
            return list(pool.map(self.compile, jobs))

    def sdk_library(self):
        src = self.sdk / "src"
        files = sorted(list(src.glob("*.c")) + list(src.glob("*.cpp")) + list((src / "readers").glob("*.cpp")))
        objects = self.build_jobs([(p, self.obj / "sdk" / (str(p.relative_to(src)) + ".o"), []) for p in files])
        lib = self.out / "libnbt-sdk.a"
        if lib.exists():
            lib.unlink()
        run([self.tool("llvm-ar"), "rcs", lib, *objects])
        return lib

    def build(self, program):
        lib = self.sdk_library()
        texture = self.compile((ROOT / "runtime/screen_texture.cpp", self.obj / "runtime/screen_texture.cpp.o", []))
        names = ["views/view.cpp", "views/original/launch_timer.c",
                 "telemetry/collector.cpp", "telemetry/decoder.c", "telemetry/store.c", "telemetry/cds.cpp"]
        legacy = [] if program == "ChassisView" else self.build_jobs(
            [(ROOT / n, self.obj / (n + ".o"), []) for n in names])
        # The distributed package contains a single executable. Carry the
        # distribution notices inside it as well as in the source checkout.
        licenses = [ROOT / "LICENSE", *sorted((ROOT / "licenses").glob("*"))]
        id6apps_notice = b"ID6Apps diagnostic conversions\n" + (ROOT / "telemetry/LICENSE-ID6Apps").read_bytes()
        notices = [p.read_bytes() for p in licenses]
        notices.append(id6apps_notice)
        notices.append((ROOT / "release/icons/ICON-LICENSE.md").read_bytes())
        notice = b"\n\n".join(notices)
        notice_c = self.obj / "notices.c"
        notice_c.write_text("const unsigned char deck_license_notice[] = {" +
                            ",".join(map(str, notice)) + ",0};\n", encoding="ascii")
        notice_object = self.compile((notice_c, self.obj / "notices.o", []))
        apps = {}
        for i, name in enumerate(PROGRAMS):
            if program and name != program:
                continue
            if name == "ChassisView":
                sources = ("chassis/main.cpp", "chassis/screen.cpp", "chassis/cds.cpp", "chassis/art/bank.cpp")
                objects = self.build_jobs([(ROOT / s, self.obj / (s + ".o"), []) for s in sources])
                attribution = (ROOT / "chassis/RECORDING.md").read_bytes()
                source = self.obj / "recording.c"
                source.write_text("const unsigned char chassis_recording_notice[] = {" +
                                  ",".join(map(str, attribution)) + ",0};\n", encoding="ascii")
                objects.extend([self.compile((source, self.obj / "recording.o", [])), "-u", "chassis_recording_notice"])
                shared = [texture, notice_object]
            else:
                jobs = [(ROOT / "runtime/main.cpp", self.obj / name / "main.o", ["DECK_APPLICATION=" + str(i)]),
                        (ROOT / "views/assets" / (name + ".cpp"), self.obj / name / "art.o", [])]
                objects = self.build_jobs(jobs)
                shared = [texture, *legacy, notice_object]
            elf = self.out / name
            run([self.tool("ld.lld"), *self.flags["NBT_QNX_LDFLAGS"], "-Map", str(elf) + ".map",
                 "-o", elf, "-u", "deck_license_notice", *objects, *shared, lib,
                 "--dynamic-list=" + str(self.sdk / "qnx/exports.list"),
                 "-lscreen", "-lEGL", "-lGLESv2", "-lsocket", "-lm", *self.flags["NBT_QNX_LDLIBS"]])
            run([self.tool("llvm-strip"), "--strip-unneeded", elf])
            if id6apps_notice not in elf.read_bytes():
                raise SystemExit("Missing ID6Apps attribution or complete MIT notice: " + name)
            dynamic = run([self.tool("llvm-readelf"), "--dyn-syms", "--dynamic", "-l", elf], capture_output=True, text=True).stdout
            if "/usr/lib/ldqnx.so.2" not in dynamic or not re.search(r"GLOBAL\s+DEFAULT\s+\d+\s+kdMain\b", dynamic):
                raise SystemExit("Missing QNX loader or exported kdMain: " + name)
            apps[name] = {"sha256": sha(elf), "size": elf.stat().st_size,
                          "needed": re.findall(r"Shared library: \[(.*?)\]", dynamic)}
        (self.out / "native-build.json").write_text(json.dumps({
            "sdk_revision":SDK_REV, "toolchain": "1.2.0", "programs":apps
        }, indent=2) + "\n", encoding="utf-8")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--sdk", type=Path, default=Path(os.environ.get("NBT_SDK_DIR", ROOT.parent / "sdk")))
    p.add_argument("--toolchain", type=Path, help="Defaults to the SDK's toolchain 1.2.0")
    p.add_argument("--output", type=Path, default=ROOT / "build")
    p.add_argument("--app", choices=PROGRAMS, help="Build one application (default: all)")
    args = p.parse_args()
    tc = args.toolchain or args.sdk / "toolchain/nbt-toolchain-1.2.0"
    CrossBuild(args.sdk, tc, args.output).build(args.app)


if __name__ == "__main__":
    main()
