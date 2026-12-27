"""Exercise disc checks and browser uploads on loopback without a commercial game.

Run from the project root with python3 -B tests/setup_test.py on Linux or WSL.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import ctypes as c
import hashlib
from http.client import HTTPConnection
from io import BytesIO
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
import time
from zipfile import ZipFile, ZIP_DEFLATED
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import game


class Status(c.Structure):
    _fields_ = [
        ("host", c.c_char * 64), ("key", c.c_char * 8), ("port", c.c_uint),
        ("received", c.c_uint64), ("total", c.c_uint64), ("message", c.c_char * 128),
        ("complete", c.c_int), ("failed", c.c_int), ("pack_only", c.c_int)
    ]


def png_pack(color):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", 2, 2, 8, 6, 0, 0, 0)) +
           chunk(b"IDAT", zlib.compress((b"\0" + bytes(color) * 2) * 2)) + chunk(b"IEND", b""))
    out = BytesIO()
    with ZipFile(out, "w", ZIP_DEFLATED) as pack:
        pack.writestr("GCF/test/tex1_2x2_0123456789abcdef_14.png", png)
    return out.getvalue()


DOL = 0x2500
ENTRY = 0x80004000


def fixture(length):
    """Two nonempty DOL sections, one directory and two file records."""
    demo = bytearray(length)
    struct.pack_into(">I", demo, 0, 256)
    struct.pack_into(">I", demo, 0x48, ENTRY)
    struct.pack_into(">I", demo, 0x90, 4)
    struct.pack_into(">I", demo, 4 * 17, 512)
    struct.pack_into(">I", demo, 0x48 + 4 * 17, ENTRY + 0x100)
    struct.pack_into(">I", demo, 0x90 + 4 * 17, length - 512)
    struct.pack_into(">I", demo, 0xe0, ENTRY)
    demo[256:] = bytes(i % 241 for i in range(length - 256))
    fst = (DOL + length + 31) & ~31
    names = b"dir\0file\0sibling\0"
    table = struct.pack(">12I", 0x01000000, 0, 4, 0x01000000, 0, 3,
                        4, fst + 128, 8, 9, fst + 136, 8) + names
    disc = bytearray(fst + 144)
    disc[:8] = b"GCFP88\x01\x07"
    disc[28:32] = bytes.fromhex("c2339f3d")
    struct.pack_into(">4I", disc, 0x420, DOL, fst, len(table), 128)
    disc[DOL:DOL + length] = demo
    disc[fst:fst + len(table)] = table
    return disc, demo, fst


def build(directory, data, config, server=False):
    header = directory / "game_config.h"
    header.write_text(game.header(config), encoding="utf-8")
    files = ["src/disc.c"]
    if server:
        files.extend(["src/setup.c", "src/setup_view.c", "src/ui.c", "src/texpack.c", "src/texpng.c"])
        syncs = directory / "syncs.c"
        syncs.write_text("unsigned test_syncs;\nint __real_fsync(int fd);\nint __wrap_fsync(int fd);\n"
                         "int __wrap_fsync(int fd) { ++test_syncs; return __real_fsync(fd); }\n")
        files.extend([str(syncs), "-Wl,--wrap=fsync"])
    library = directory / f"probe-{len(data)}.so"
    subprocess.run([os.environ.get("CC", "clang"), "-std=gnu11", "-O2", "-pthread",
                    "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC",
                    "-I" + str(directory), "-Isrc", *files, "-o", library],
                   env=dict(os.environ, TMPDIR=str(directory)), check=True)
    lib = c.CDLL(str(library))
    lib.setup_valid_disc.argtypes = [c.c_char_p]
    if server:
        lib.setup_start.argtypes = lib.setup_start_pack.argtypes = [c.c_char_p]
        lib.setup_poll.argtypes = [c.POINTER(Status)]
        lib.setup_discard_partial.argtypes = [c.c_char_p]
        lib.setup_discard_partial.restype = None
        lib.setup_poll.restype = lib.setup_stop.restype = lib.setup_draw.restype = None
        lib.setup_draw.argtypes = [c.POINTER(c.c_uint32), c.c_int, c.POINTER(Status)]
    return lib


def check_disc(folder, path):
    for n in (8192, 8192 + 55, 8192 + 56, 256 * 1024 + 63):
        disc, exe, fst = fixture(n)
        path.write_bytes(disc)
        info = game.inspect(path)
        assert info.dol == exe and info.files == 2 and info.dol_sha256 == hashlib.sha256(exe).hexdigest()
        cfg = game.validate(dict(name="R&D <Demo>", title_id="PPSA99001", version="01.000.000",
                                 **info.identity()))
        lib = build(folder, exe, cfg, server=n > 8192 + 56)
        assert lib.setup_valid_disc(bytes(path)), n
        path.write_bytes(disc + b"extra padding")
        assert lib.setup_valid_disc(bytes(path)), n

    mutations = {
        0: b"XYZ", 6: b"\0", 7: b"\0", 28: b"\0", 32: b"x"*1024, DOL + 0xe0: b"\0",
        DOL + len(exe) - 1: b"\xff", 0x424: b"\xff", 0x428: b"\xff", 0x42c: b"\xff",
        fst: b"\0", fst + 4: b"\xff", fst + 8: b"\xff", fst + 16: b"\x01", fst + 20: b"\xff",
        fst + 24: b"\x02", fst + 28: b"\xff", fst + 32: b"\xff", fst + 39: b"\xee",
        fst + 48 + len(b"dir\0file\0sibling"): b"x",
    }
    for start, buf in mutations.items():
        broken = bytearray(disc)
        broken[start:start+len(buf)] = buf
        path.write_bytes(broken)
        assert not lib.setup_valid_disc(bytes(path)), start
        try:
            game.check_disc(cfg, game.inspect(path))
        except ValueError:
            pass
        else:
            raise AssertionError(f"planner accepted malformed disc at {start}")
    for length in (0, 0x43f, DOL + 255, len(disc) - 1):
        path.write_bytes(disc[:length])
        assert not lib.setup_valid_disc(bytes(path)), length
    print("SHA-256, revision, disc number, DOL and file-table checks passed")
    return lib, bytes(disc)


def check_uploads(server, folder, disc):
    def poll():
        state = Status()
        server.setup_poll(c.byref(state))
        return state

    def start(pack_only=False):
        launch = server.setup_start_pack if pack_only else server.setup_start
        assert launch(bytes(folder)), poll().message
        state = poll()
        assert not state.failed and not state.complete and state.pack_only == pack_only
        assert state.host == b"127.0.0.1" and state.key.isdigit() and len(state.key) == 6
        return (state.host.decode(), state.port), state.key.decode()

    def request(method, target, body=None, size=None):
        conn = HTTPConnection(*address, timeout=5, blocksize=65536)
        try:
            headers = {} if size is None else {"Content-Length": str(size)}
            conn.request(method, target, body, headers)
            resp = conn.getresponse()
            return resp.status, resp.read()
        finally:
            conn.close()

    def finish():
        for _ in range(100):
            if poll().complete:
                break
            time.sleep(.01)
        assert poll().complete and not poll().failed
        server.setup_stop()

    image = folder / "game.iso"
    part = folder / "game.iso.part"
    textures = folder / "textures.zip"
    temp = folder / "textures.zip.part"
    image.write_bytes(b"old incomplete file")
    try:
        address, key = start()
        status, body = request("GET", "/")
        assert status == 200 and b'data-pack-only="0"' in body
        # Allow row padding and ensure the TV image respects it.
        stride = 1936
        pixels = (c.c_uint32 * (stride * 1080))()
        server.setup_draw(pixels, stride, c.byref(poll()))
        assert pixels[0] and pixels[stride * 1079 + 1919]
        assert all(not pixels[stride * y + 1920] for y in range(1080))
        assert b'R&amp;D &lt;Demo&gt;' in body and b'R&D <Demo>' not in body
        assert b'data-id="GCFP88" data-number="1" data-revision="7"' in body
        assert request("GET", "/game.iso")[0] == request("GET", "/textures.zip")[0] == 404
        assert request("POST", "/check?key=bad")[0] == 403
        assert request("POST", "/check?key=" + key)[0] == 200
        assert request("PUT", "/iso?key=bad", b"wrong PIN")[0] == 403
        assert request("PUT", "/pack?key=bad", b"wrong PIN")[0] == 403
        # The answer to a refused upload must survive the bytes still arriving.
        body = bytes(8 << 20)
        for _ in range(3):
            assert request("PUT", "/iso?key=bad", body)[0] == 403
        dest = "/pack?key=" + key
        assert request("PUT", dest, b"", 1459978241)[0] == 413
        assert request("PUT", dest, b"not a ZIP")[0] == 422
        assert not textures.exists() and not temp.exists()
        red = png_pack((255, 0, 0, 255))
        assert request("PUT", dest, red)[0] == 200
        assert textures.read_bytes() == red and not poll().complete
        target = "/iso?key=" + key
        assert request("PUT", target, b"not an ISO")[0] == 422
        assert request("PUT", target, b"", 1459978241)[0] == 413
        with socket.create_connection(address, timeout=5) as client:
            client.sendall(f"PUT {target} HTTP/1.1\r\nContent-Length: 500\r\n".encode())
            client.sendall(b"Expect: 100-continue\r\n\r\n")
            assert b"100 Continue" in client.recv(200)
            client.sendall(b"incomplete")
            client.shutdown(socket.SHUT_WR)
            assert b"400 Bad Request" in client.recv(512)
        assert not part.exists() and image.read_bytes() == b"old incomplete file"
        with socket.create_connection(address, timeout=5) as client:
            client.sendall(f"PUT {target} HTTP/1.1\r\nContent-Length: 500\r\n\r\nx".encode())
            for _ in range(100):
                if poll().received:
                    break
                time.sleep(.01)
            assert poll().received == 1
            before = time.monotonic()
            server.setup_stop()
            assert time.monotonic() - before < 2
        assert not part.exists() and image.read_bytes() == b"old incomplete file"

        # Closing the game during an upload can leave partial files.
        part.write_bytes(b"cut off")
        temp.write_bytes(b"cut off")
        server.setup_discard_partial(bytes(folder))
        assert not part.exists() and not temp.exists()
        assert image.read_bytes() == b"old incomplete file" and textures.read_bytes() == red

        address, key = start()
        synced = c.c_uint.in_dll(server, "test_syncs").value
        assert request("PUT", "/iso?key=" + key, disc)[0] == 200
        finish()
        assert c.c_uint.in_dll(server, "test_syncs").value == synced + 1
        assert image.read_bytes() == disc and not part.exists()
        assert server.setup_start(bytes(folder)) and poll().complete and not poll().port
        server.setup_stop()
        print("Loopback setup, code checks, interruption, local install and launch skip passed")

        address, key = start(pack_only=True)
        assert b'data-pack-only="1"' in request("GET", "/")[1]
        assert request("PUT", "/iso?key=" + key, b"no disc changes")[0] == 404
        dest = "/pack?key=" + key
        assert request("PUT", dest, red[:-3])[0] == 422
        assert textures.read_bytes() == red and not temp.exists()
        green = png_pack((0, 255, 0, 255))
        assert request("PUT", dest, green)[0] == 200
        finish()
        assert textures.read_bytes() == green and image.read_bytes() == disc
        print("Texture upload, pack-only mode and replacement passed")
    finally:
        server.setup_stop()


if __name__ == "__main__":
    root = Path("build/setup-check").resolve()
    root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=root) as temp:
        directory = Path(temp)
        lib, image = check_disc(directory, directory / "test.iso")
        check_uploads(lib, directory, image)
