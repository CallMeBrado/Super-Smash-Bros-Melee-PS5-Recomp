# SPDX-License-Identifier: GPL-3.0-or-later
"""Prepare a pinned Mozilla CA snapshot for the console TLS client."""
import hashlib
from pathlib import Path
import re
import tempfile
import urllib.request

SOURCE = "https://curl.se/ca/cacert-2026-12-03.pem"
SHA256 = "e356a5219f234da64b8589947e3a6f1ed9fc0906358c8d354d804bf3c0ff2f12"


def _write(path, data):
    if path.is_file() and path.read_bytes() == data:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=path.parent) as stage:
        tmp = Path(stage) / path.name
        tmp.write_bytes(data)
        tmp.replace(path)


def header(folder, pem):
    certs = re.findall(rb"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----", pem, re.S)
    if not certs:
        raise ValueError("Empty trust store")
    lines = ["static const unsigned char gcf_roots[] ="]
    for cert in certs:
        for line in cert.decode("ascii").splitlines():
            if not re.fullmatch(r"[A-Za-z0-9+/= -]+", line):
                raise ValueError("Invalid trust store certificate")
            lines.append(f'"{line}\\n"')
    _write(folder / "gcf_roots.h", ("\n".join(lines) + ";\n").encode("ascii"))


def prepare():
    path = Path(".local") / SOURCE.rsplit("/", 1)[1]
    folder = Path("build/tls/roots")
    if path.is_file():
        pem = path.read_bytes()
    else:
        with urllib.request.urlopen(SOURCE, timeout=30) as response:
            pem = response.read(1024 * 1024)
    if hashlib.sha256(pem).hexdigest() != SHA256:
        raise ValueError("Unexpected CA snapshot checksum")
    _write(path, pem)
    header(folder, pem)
    return folder


if __name__ == "__main__":
    print(prepare())
