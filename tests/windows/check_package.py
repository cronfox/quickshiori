"""Check the native binaries in an unpacked QuickShiori Windows package."""

import argparse
from pathlib import Path
import struct


MACHINES = {
    "windows-i386": 0x014C,
    "windows-amd64": 0x8664,
    "windows-aarch64": 0xAA64,
}
BINARIES = {
    "quickshiori.dll", "qjs.dll", "quickjs_sqlite3.dll", "ukadll.dll",
    "ukafmo.dll", "winrtmc.dll", "winrtmc_plugin.dll", "qjs.exe",
}


def check_image(path, target):
    with path.open("rb") as image:
        dos = image.read(64)
        if len(dos) != 64 or dos[:2] != b"MZ":
            raise ValueError("invalid or truncated DOS header")
        # e_lfanew points past the variable-length DOS stub to the PE signature.
        offset, = struct.unpack_from("<I", dos, 0x3C)
        image.seek(offset)
        header = image.read(24)
        if offset < 64 or len(header) != 24 or header[:4] != b"PE\0\0":
            raise ValueError(f"invalid or truncated PE header at offset {offset:#x}")
        machine, sections, optional_size, flags = struct.unpack_from("<HH12xHH", header, 4)
        expected = MACHINES[target]
        if machine != expected:
            raise ValueError(f"expected {target} PE machine 0x{expected:04x}, got 0x{machine:04x}")
        if not flags & 0x0002 or bool(flags & 0x2000) != (path.suffix == ".dll"):
            raise ValueError(f"PE characteristics 0x{flags:04x} do not match {path.suffix}")

        # PE32 and PE32+ have different fixed-size optional headers before the data directories.
        magic, minimum = (0x10B, 96) if machine == 0x014C else (0x20B, 112)
        if optional_size < minimum or image.read(2) != struct.pack("<H", magic):
            raise ValueError(f"invalid PE optional header for {target}")
        size = image.seek(0, 2)
        table = offset + len(header) + optional_size
        if not 1 <= sections <= 96 or table + sections * 40 > size:
            raise ValueError("invalid or truncated PE section table")
        image.seek(table)
        for index in range(sections):
            length, start = struct.unpack_from("<II", image.read(40), 16)
            if start + length > size:
                raise ValueError(f"truncated PE section {index + 1}")


def check_package(root, target):
    actual = {path.relative_to(root).as_posix() for path in root.rglob("*")
              if path.suffix.lower() in (".dll", ".exe") and path.is_file()}
    if actual != BINARIES:
        missing = ", ".join(sorted(BINARIES - actual)) or "none"
        extra = ", ".join(sorted(actual - BINARIES)) or "none"
        raise SystemExit(f"{root}: missing binaries: {missing}; unexpected binaries: {extra}")
    for name in sorted(BINARIES):
        try:
            check_image(root / name, target)
        except (OSError, ValueError) as error:
            raise SystemExit(f"{root / name}: {error}") from error


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=MACHINES)
    parser.add_argument("root", type=Path)
    args = parser.parse_args()
    check_package(args.root, args.target)
    print(f"Verified {len(BINARIES)} native binaries for {args.target} in {args.root}")
