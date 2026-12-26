"""Drive a temporary QuickShiori Ghost through the native YASSP CLI."""

import argparse
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import zlib


ENTRY = r'''
import { open } from "qjs:std";

let savePath;
let greeting;

globalThis.__shiori_load = dir => {
    savePath = dir + "/session.txt";
    greeting = "待機";
};

globalThis.__shiori_request = raw => {
    const id = /\r\nID: ([^\r\n]+)\r\n/.exec(raw)?.[1];
    if (id === "OnBoot") {
        greeting = "こんにちは";
    } else if (id === "OnGreet") {
        const guest = /\r\nReference0: ([^\r\n]+)\r\n/.exec(raw)[1];
        greeting += "、" + guest;
    } else {
        return "SHIORI/3.0 204 No Content\r\nCharset: UTF-8\r\n\r\n";
    }
    return "SHIORI/3.0 200 OK\r\nCharset: UTF-8\r\nSender: QuickShiori\r\n" +
           `Value: \\0${greeting}\\e\r\n\r\n`;
};

globalThis.__shiori_unload = () => {
    const file = open(savePath, "a");
    file.puts(greeting + "\n");
    file.close();
};
'''


def make_shell(root):
    # Even a headless boot renders surface zero. Supply one RGBA pixel.
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    shell = root / "shell/master"
    shell.mkdir(parents=True)
    (shell / "descript.txt").write_text("charset,UTF-8\ntype,shell\nname,master\n", encoding="utf-8")
    (shell / "surface0.png").write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(b"\x00\x30\x60\x90\xff"))
        + chunk(b"IEND", b"")
    )


def exercise(root, yassp, shiori, qjs):
    master = root / "ghost/master"
    master.mkdir(parents=True)
    shutil.copyfile(shiori, master / shiori.name)
    shutil.copyfile(qjs, master / qjs.name)
    (master / "descript.txt").write_text(
        "charset,UTF-8\ntype,ghost\nname,QuickShiori\nsakura.name,Alice\nkero.name,Bob\n"
        f"shiori,{shiori.name}\nshiori.encoding,UTF-8\n", encoding="utf-8")
    (master / "index.js").write_text(ENTRY, encoding="utf-8")
    make_shell(root)
    event = root / "greet.req"
    event.write_bytes("GET SHIORI/3.0\r\nCharset: UTF-8\r\nSender: Guest\r\n"
                      "ID: OnGreet\r\nReference0: 雪と桜\r\n\r\n".encode())

    # The same event goes directly to a fresh module, but follows OnBoot in a Ghost.
    saved = master / "session.txt"
    for command, greeting in (
        (("module", "shiori", master / shiori.name, event), "待機、雪と桜"),
        (("boot", root), "こんにちは"),
        (("request", root, event), "こんにちは、雪と桜"),
    ):
        result = subprocess.run([yassp, *command], cwd=root, stdin=subprocess.DEVNULL,
                                stdout=subprocess.PIPE, timeout=5, check=True)
        expected = ("SHIORI/3.0 200 OK\r\nCharset: UTF-8\r\nSender: QuickShiori\r\n"
                    f"Value: \\0{greeting}\\e\r\n\r\n").encode()
        if result.stdout != expected:
            raise AssertionError(f"YASSP {command[0]}: expected {expected!r}, got {result.stdout!r}")
        state = saved.read_text(encoding="utf-8") if saved.exists() else None
        if state != greeting + "\n":
            raise AssertionError(f"YASSP {command[0]} unload: expected one save of {greeting!r}, got {state!r}")
        saved.unlink()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("yassp", type=Path)
    parser.add_argument("shiori", type=Path)
    parser.add_argument("qjs", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="QuickShiori 伺か-") as folder:
        exercise(Path(folder).resolve(), args.yassp.resolve(strict=True), args.shiori, args.qjs)
