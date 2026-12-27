# SPDX-License-Identifier: GPL-3.0-or-later
"""Linux integration test. All requests go to a throwaway IPv4 loopback server."""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import socket
import ssl
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import secure_transport, trust_roots

CLIENT = r'''
#include "https_post.h"
#include "reports/dns.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

/* Live View: several requests on one connection, then a dead one. */
static void keep(unsigned port) {
    char reply[32], body[40000];
    memset(body, 'x', sizeof body);
    for (int i = 0; i < 5; i++) {
        int status = https_post_keep("127.0.0.1", port, "/keep", "text/plain", body,
                                     i == 1 ? sizeof body : 5, reply, sizeof reply, NULL);
        printf("%d|%s ", status, reply);
        if (i == 3) https_close();
    }
    https_close();
    https_close();
}

int main(int argc, char **argv) {
    assert(argc == 2 || argc == 3);
    unsigned port = atoi(argv[1]);
    if (argc == 3) { keep(port); return 0; }
    uint8_t q[512], a[512];
    size_t n = gcf_dns_query(q, "demo.invalid", 175);
    assert(n && !gcf_dns_query(a, "demo..invalid", 175));
    memcpy(a, q, n);
    a[2] = 0x81;
    a[7] = 1;
    memcpy(a+n, "\xc0\x0c\0\1\0\1\0\0\0\5\0\4\x7f\0\0\1", 16);
    uint32_t ip = gcf_dns_answer(q, n, a, n+16);
    assert(!memcmp(&ip, "\x7f\0\0\1", 4));
    assert(!gcf_dns_answer(q, n, a, n+15));
    a[1] ^= 1;
    assert(!gcf_dns_answer(q, n, a, n+16));

    const char *host = "127.0.0.1";
    char reply[32] = "stale";
    _Atomic bool cancel = true;
    assert(!https_post(host, port, "/", "text/plain", NULL, 0, reply, sizeof reply, &cancel));
    assert(!*reply);
    assert(!https_post(host, port, "/\r\n", "text/plain", NULL, 0, reply, sizeof reply, NULL));
    int status = https_post(host, port, "/test", "text/plain", "hello", 5,
                            reply, sizeof reply, NULL);
    printf("%d|%s", status, reply);
}
'''


def certificate(folder, ip):
    def openssl(*args):
        subprocess.run(["openssl", *args], cwd=folder, check=True, stdout=subprocess.DEVNULL)

    key = folder / "server.key"
    cert = folder / "server.pem"
    params = ["-nodes", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256"]
    if not (folder / "ca.pem").exists():
        openssl("req", "-x509", *params, "-subj", "/CN=Loopback Test CA", "-days", "1",
                "-addext", "basicConstraints=critical,CA:TRUE", "-out", "ca.pem", "-keyout", "ca.key")
    openssl("req", "-new", *params, "-subj", "/CN=Test Server", "-keyout", key,
            "-addext", f"subjectAltName=IP:{ip}", "-out", "server.csr")
    openssl("x509", "-req", "-in", "server.csr", "-days", "1", "-CA", "ca.pem", "-CAkey",
            "ca.key", "-copy_extensions", "copy", "-out", cert)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, key)
    return context


def client(out, headers, archive):
    subprocess.run(["clang", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-pthread",
                    "-DGCF_HTTPS", "-Isrc", "-I" + str(headers), *secure_transport.flags(),
                    "src/https_post.c", "-x", "c", "-", "-x", "none", archive, "-o", out],
                   input=CLIENT, text=True, check=True)
    return out


def request(program, context, response, expected):
    with socket.socket() as listener, ThreadPoolExecutor(1) as pool:
        listener.settimeout(5)
        listener.bind(("127.0.0.1", 0))
        listener.listen()
        port = listener.getsockname()[1]
        run = pool.submit(subprocess.check_output, [program, str(port)], timeout=10, text=True)
        conn, _ = listener.accept()
        with conn:
            conn.settimeout(5)
            try:
                stream = context.wrap_socket(conn, server_side=True)
            except ssl.SSLError:
                if response is not None:
                    raise
            else:
                with stream:
                    assert response is not None, "client accepted an invalid certificate"
                    data = b""
                    while not data.endswith(b"\r\n\r\nhello"):
                        part = stream.recv(2048)
                        assert part and len(data) < 4096, "bad POST"
                        data += part
                    assert data.startswith(f"POST /test HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\n".encode())
                    assert b"\r\nContent-Type: text/plain\r\nContent-Length: 5\r\n" in data
                    stream.sendall(response)
        result = run.result()
        assert result == expected, (result, expected)


def keep_alive(program, context):
    """Two requests share a connection. The server drops it before the third,
    which must arrive once on a new one. https_close() ends that one, and a
    reply that asks to close is not reused."""
    log = []

    def receive(stream):
        data = b""
        while b"\r\n\r\n" not in data:
            part = stream.recv(4096)
            if not part:
                return None
            data += part
        head, _, body = data.partition(b"\r\n\r\n")
        assert head.startswith(b"POST /keep HTTP/1.1\r\n") and b"\r\nConnection: keep-alive" in head
        size = int(head.split(b"Content-Length: ")[1].split(b"\r\n")[0])
        while len(body) < size:
            body += stream.recv(65536)
        assert body == b"x" * size
        return size

    def serve(listener, count, extra=b""):
        conn, _ = listener.accept()
        conn.settimeout(5)
        with context.wrap_socket(conn, server_side=True) as stream:
            for _ in range(count):
                size = receive(stream)
                assert size
                log.append(size)
                stream.sendall(b"HTTP/1.1 200 OK\r\n" + extra + b"Content-Length: 2\r\n\r\nok")
            if count == 2 and len(log) > 2:
                assert receive(stream) is None, "https_close left the connection open"

    with socket.socket() as listener, ThreadPoolExecutor(1) as pool:
        listener.settimeout(5)
        listener.bind(("127.0.0.1", 0))
        listener.listen()
        run = pool.submit(subprocess.check_output, [program, str(listener.getsockname()[1]), "keep"],
                          timeout=20, text=True)
        serve(listener, 2)
        serve(listener, 2)
        serve(listener, 1, b"Connection: close\r\n")
        assert run.result() == "200|ok " * 5, run.result()
    assert log == [5, 40000, 5, 5, 5], log


def main():
    os.chdir(ROOT)
    Path("build").mkdir(exist_ok=True)
    archive = secure_transport.build("host")
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as temp:
        folder = Path(temp)
        os.environ["TMPDIR"] = temp
        valid = certificate(folder, "127.0.0.1")
        wrong_name = certificate(folder, "127.0.0.2")
        trust_roots.header(folder, (folder / "ca.pem").read_bytes())
        local = client(folder / "local", folder, archive)
        public = client(folder / "public", trust_roots.prepare(), archive)
        request(public, valid, None, "0|")
        keep_alive(local, valid)
        request(local, wrong_name, None, "0|")
        request(local, valid, b"HTTP/1.1 201 Created\r\nContent-Length: 2\r\n\r\nok", "201|ok")
        request(local, valid, b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
                b"2\r\nhi\r\n3\r\n123\r\n0\r\n\r\n", "200|hi123")
        request(local, valid, b"HTTP/1.1 200 OK\r\nContent-Length: 32\r\n\r\n" + b"x" * 32, "0|")
        request(local, valid, b"HTTP/1.1 200 OK\r\nContent-Length: 1\r\nContent-Length: 1\r\n\r\nx", "0|")
    print("HTTPS loopback, certificate verification, DNS parsing and framing passed")


if __name__ == "__main__":
    main()
