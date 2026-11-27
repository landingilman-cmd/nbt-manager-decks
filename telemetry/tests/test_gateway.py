"""Compile the public gateway reader and exercise its file format without a vehicle."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    compiler = sys.argv[1:] or ["cc"]
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        driver = work / "test.c"
        driver.write_text(
            '#include "gateway.h"\n'
            'int main(int argc, char **argv) {\n'
            '    if (argc != 2) return 1;\n'
            '    printf("%08lx", (unsigned long)deck_read_gateway(argv[1]));\n'
            '    return 0;\n}\n',
            encoding="ascii",
        )
        exe = work / ("test.exe" if os.name == "nt" else "test")
        subprocess.run([*compiler, "-std=c11", "-I", Path(__file__).resolve().parents[1],
                        driver, "-o", exe], check=True)

        def check(directory, expected):
            actual = subprocess.check_output([exe, directory], text=True)
            if actual != expected:
                raise AssertionError(f"expected {expected}, got {actual}")

        check("", "00000000")
        check(work, "00000000")
        path = work / "gateway-ip.txt"
        for value, expected in (
            (b"169.254.42.7", "a9fe2a07"),
            (b"169.254.254.255\r\n", "a9fefeff"),
            (b"169.254.1.0\n", "a9fe0100"),
        ):
            path.write_bytes(value)
            check(work, expected)
        for value in (
            b"", b"169.254.0.1", b"169.254.255.1", b"169.254.42.256",
            b"169.254.042.7", b"169.254.1.", b"169.254..7", b"192.168.1.1",
            b"127.0.0.1", b"gateway.local", b"169.254.42.7:6801", b"169.254.42.7\x00",
            b"169.254.42.7\n\n", b"169.254.42.7\n1", b"169.254.42.7" + b" " * 128,
        ):
            path.write_bytes(value)
            check(work, "00000000")
    print("Gateway file checks passed")


if __name__ == "__main__":
    main()
