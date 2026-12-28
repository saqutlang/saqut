#!/usr/bin/env python3
"""The HTTPS server of std `http`: tests/https_server.py <saqut>

One saQut server, driven by Python's `ssl` with certificates made here. Everything stays on
127.0.0.1. Exit 77 (skipped): no `openssl` command or no libssl.
"""
import os
import select
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.dont_write_bytecode = True
from https import CA_CONFIG, make_ca, make_certificates, openssl  # noqa: E402,F401

FAILURES = []

SERVER = r"""
import { httpListen, httpFetch, HttpServer, HttpServerOptions, HttpExchange, HttpBody,
         HttpHeader, HttpResponse, HttpFetch, textResponse } from "http";
import { Connection } from "net";
import { readFile } from "fs";
import { args } from "sys";
import { write } from "stderr";

byte[] file(path : string) {
    return readFile(path) catch e {
        yield [];
    };
}

int number(text : string) {
    return int.parse(text) catch e {
        yield 0;
    };
}

void answer(exchange : HttpExchange, server : HttpServer, served : string) {
    let path : string = exchange.request.path;
    if (path == "/echo") {
        let response : HttpResponse = textResponse(200, "");
        response.body = exchange.request.body;
        exchange.reply(response) catch e {
            print("reply: " + e.message);
        };
    } else if (path == "/count") {
        let total : int = 0;
        while (true) {
            let part : byte[] = exchange.read(8000) catch e {
                print("read: " + e.message);
                return;
            };
            if (part.isEmpty()) {
                break;
            }
            total += part.length;
        }
        exchange.reply(textResponse(200, total.toString())) catch e {
            print("reply: " + e.message);
        };
    } else if (path == "/big") {
        let response : HttpResponse = textResponse(200, "");
        response.body = byte.create(number(exchange.request.query));
        exchange.reply(response) catch e {
            print("reply: " + e.message);
        };
    } else if (path == "/empty") {
        exchange.reply(textResponse(204, "")) catch e {
            print("reply: " + e.message);
        };
    } else if (path == "/stream" || path == "/cut") {
        let none : HttpHeader[] = [];
        let body : HttpBody = exchange.start(200, none) catch e {
            print("start: " + e.message);
            return;
        };
        for (let i : int = 0; i < 3; i += 1) {
            body.write("part\n" as byte[]) catch e {
                print("write: " + e.message);
                return;
            };
        }
        if (path == "/cut") {
            let nothing : int[] = [];
            print(nothing[1]);
        }
        body.close() catch e {
            print("close: " + e.message);
        };
    } else if (path == "/file") {
        exchange.replyFile(served) catch e {
            print("file: " + e.message);
        };
    } else if (path == "/ws") {
        let none : HttpHeader[] = [];
        let connection : Connection = exchange.upgrade(none) catch e {
            print("upgrade: " + e.message);
            return;
        };
        while (true) {
            let data : byte[] = connection.read(65536) catch e {
                break;
            };
            if (data.isEmpty()) {
                break;
            }
            connection.write(data) catch e {
                break;
            };
        }
        connection.close();
    } else if (path == "/certificate") {
        // "<certificate file> <key file>" in the body
        let names : string[] = (exchange.request.body as string).split(" ");
        let said : string = "set";
        server.setCertificate(file(names[0]), file(names[1])) catch e {
            said = e.type.toString() + ": " + e.message;
        };
        exchange.reply(textResponse(200, said)) catch e {
            print("reply: " + e.message);
        };
    } else if (path == "/closed") {
        server.close();
        let said : string = "set";
        server.setCertificate([], []) catch e {
            said = e.message;
        };
        server.setCertificate(file(served), file(served)) catch e {
            said = e.message;
        };
        let good : string[] = (exchange.request.body as string).split(" ");
        server.setCertificate(file(good[0]), file(good[1])) catch e {
            said = e.message;
        };
        exchange.reply(textResponse(200, said)) catch e {
            print("reply: " + e.message);
        };
    } else if (path == "/stop") {
        exchange.reply(textResponse(200, "stopping")) catch e {
            print("reply: " + e.message);
        };
        server.close();
    } else {
        exchange.reply(textResponse(200, "ok")) catch e {
            print("reply: " + e.message);
        };
    }
}

// `plain`: a server without a certificate is given one.
int plain(certificate : string, key : string) {
    let server : HttpServer = httpListen("127.0.0.1", 0) catch e {
        return 1;
    };
    server.setCertificate(file(certificate), file(key)) catch e {
        print(e.message);
    };
    server.close();
    return 0;
}

// `serve <certificate> <key> <maxConnections> <requestTimeout> <stream> <file>`;
// `get <url> <certificates>` asks with the client of the same module.
int main() {
    let given : string[] = args();
    if (given[0] == "plain") {
        return plain(given[1], given[2]);
    }
    if (given[0] == "get") {
        let request : HttpFetch = {url = given[1]};
        request.certificates = file(given[2]);
        let got : HttpResponse = httpFetch(request) catch e {
            print(e.message);
            return 0;
        };
        print(got.status.toString() + " " + (got.body as string));
        return 0;
    }
    let options : HttpServerOptions = {maxBody = 16000000,
                                       maxConnections = number(given[3]),
                                       requestTimeout = number(given[4]),
                                       streamBodies = given[5] == "1"};
    if (given[1] != "-") {
        options.certificate = file(given[1]);
    }
    if (given[2] != "-") {
        options.key = file(given[2]);
    }
    let server : HttpServer = httpListen("127.0.0.1", 0, options) catch e {
        print(e.type.toString() + ": " + e.message);
        return 1;
    };
    write(server.port.toString() + "\n") catch e {
    };
    while (true) {
        let next : opt<HttpExchange> = server.accept() catch e {
            print("accept: " + e.message);
            return 1;
        };
        let exchange : HttpExchange = next else {
            break;
        };
        spawn answer(copy exchange, copy server, given[6]);
    }
    return 0;
}
"""


def check(name, expected, actual):
    if expected != actual:
        FAILURES.append("%s: expected %r, got %r" % (name, expected, actual)[:600])


def has(name, part, text):
    if part not in text:
        FAILURES.append("%s: expected %r in %r" % (name, part, text[:600]))


def trusting(authority):
    context = ssl.create_default_context(cafile=str(authority))
    # the certificates made here lack key identifiers, which newer Pythons ask for by default
    context.verify_flags &= ~getattr(ssl, "VERIFY_X509_STRICT", 0)
    return context


class Server:
    def __init__(self, command, folder, leaf="good", connections=1000, timeout=30000,
                 stream=False, workers=None, plain=False):
        # an ASan build keeps freed memory back, which `busy` would take for growth
        environment = dict(os.environ,
                           ASAN_OPTIONS="quarantine_size_mb=1:thread_local_quarantine_size_kb=64")
        if workers:
            environment["SAQUT_WORKERS"] = str(workers)
        files = ["-", "-"] if plain else [str(Path(folder, leaf + ".pem")),
                                          str(Path(folder, leaf + ".key"))]
        self.process = subprocess.Popen(
            command + ["serve"] + files + [str(connections), str(timeout), str(int(stream)),
                                           str(Path(folder, "served.txt"))],
            env=environment, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        ready = select.select([self.process.stderr], [], [], 60)[0]
        line = self.process.stderr.readline() if ready else b""
        if not line.strip().isdigit():
            self.process.kill()
            raise RuntimeError("the server did not start: %r" % line)
        self.port = int(line)
        self.context = None
        if not plain:
            self.context = trusting(Path(folder, "ca.pem"))
        self.lines = []  # the panic report of `/cut`, mostly
        threading.Thread(target=lambda: self.lines.extend(self.process.stderr),
                         daemon=True).start()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait()

    def tcp(self, timeout=20):
        return socket.create_connection(("127.0.0.1", self.port), timeout=timeout)

    def connect(self, context=None, timeout=20):
        sock = self.tcp(timeout)
        context = context or self.context
        if context is None:
            return sock
        # an end without close_notify raises, so a cut off stream is seen
        return context.wrap_socket(sock, server_hostname="localhost", suppress_ragged_eofs=False)

    def alive(self, name):
        with self.connect() as sock:
            sock.sendall(get("/", close=True))
            check(name + ": the server still serves", b"ok", response(Reader(sock))[1])


def get(path, method="GET", close=False, fields="", body=b""):
    if body:
        fields += "Content-Length: %d\r\n" % len(body)
    if close:
        fields += "Connection: close\r\n"
    return ("%s %s HTTP/1.1\r\nHost: localhost\r\n%s\r\n" % (method, path, fields)).encode() + body


class Reader:
    def __init__(self, sock):
        self.sock, self.buffer = sock, b""

    def more(self):
        part = self.sock.recv(1 << 20)
        self.buffer += part
        return part

    def until(self, mark):
        while mark not in self.buffer:
            if not self.more():
                raise EOFError(self.buffer[-200:])
        found, self.buffer = self.buffer.split(mark, 1)
        return found

    def take(self, count):
        while len(self.buffer) < count:
            if not self.more():
                raise EOFError(len(self.buffer))
        found, self.buffer = self.buffer[:count], self.buffer[count:]
        return found


def response(reader, head=False):
    """(status, body, headers) of the next response."""
    lines = reader.until(b"\r\n\r\n").split(b"\r\n")
    status = int(lines[0].split()[1])
    headers = dict((k.lower(), v.strip()) for k, v in (line.split(b":", 1) for line in lines[1:]))
    body = b""
    if head or status in (101, 204, 304):
        pass
    elif headers.get(b"transfer-encoding") == b"chunked":
        while True:
            size = int(reader.until(b"\r\n"), 16)
            body += reader.take(size)
            reader.take(2)
            if size == 0:
                break
    else:
        body = reader.take(int(headers.get(b"content-length", 0)))
    return status, body, headers


def ended(name, reader):
    """The server ends the stream, with close_notify."""
    try:
        check(name + ": end", b"", reader.more())
    except ssl.SSLEOFError:
        FAILURES.append(name + ": ended without close_notify")


def refused(sock):
    """What a connection that is not taken gets back."""
    try:
        data = b""
        while True:
            part = sock.recv(4096)
            if not part:
                return data
            data += part
    except ConnectionError:
        return data


# ---- what `httpListen` refuses

def startup(command, folder):
    def path(name):
        return str(Path(folder, name))

    Path(folder, "empty").write_bytes(b"")
    Path(folder, "junk").write_bytes(b"junk\n")
    Path(folder, "broken.pem").write_bytes(
        Path(folder, "good.pem").read_bytes() + b"-----BEGIN CERTIFICATE-----\nAAAA\n"
        b"-----END CERTIFICATE-----\n")
    openssl(folder, "ec", "-in", "good.key", "-aes256", "-passout", "pass:secret", "-out",
            "locked.key")
    cases = [
        ("certificate alone", "good.pem", None, "`certificate` is given without `key`"),
        ("key alone", None, "good.key", "`key` is given without `certificate`"),
        ("empty certificate", "empty", "good.key", "holds no certificate"),
        ("junk certificate", "junk", "good.key", "holds no certificate"),
        ("broken second certificate", "broken.pem", "good.key", "is not a certificate"),
        ("a key as certificate", "good.key", "good.key", "holds no certificate"),
        ("empty key", "good.pem", "empty", "without a password"),
        ("junk key", "good.pem", "junk", "without a password"),
        ("a certificate as key", "good.pem", "good.pem", "without a password"),
        ("key with a password", "good.pem", "locked.key", "without a password"),
        ("key of another certificate", "good.pem", "other.key", "is not the key of"),
    ]
    secrets = [line for name in ("good.key", "other.key")
               for line in Path(folder, name).read_text().split("\n")[1:-2]]
    for name, certificate, key, part in cases:
        done = subprocess.run(
            command + ["serve", path(certificate) if certificate else "-",
                       path(key) if key else "-", "10", "1000", "0", "-"],
            capture_output=True, text=True, timeout=60, stdin=subprocess.DEVNULL,
            start_new_session=True)
        has(name, "InvalidArgument: httpListen \"127.0.0.1\": ", done.stdout)
        has(name, part, done.stdout)
        check(name + ": exit", (1, ""), (done.returncode, done.stderr))
        check(name + ": no key in the text", False,
              any(line in done.stdout + done.stderr for line in secrets))


# ---- requests

def requests(server, folder):
    with server.connect() as sock:
        check("TLS 1.3", "TLSv1.3", sock.version())
        reader = Reader(sock)
        for turn in range(3):
            sock.sendall(get("/"))
            check("keep-alive %d" % turn, (200, b"ok"), response(reader)[:2])
        sock.sendall(get("/", "HEAD") + get("/empty") + get("/stream") + get("/echo", "POST",
                     body=b"abc") + get("/", close=True))
        check("pipelined HEAD", (200, b""), response(reader, head=True)[:2])
        check("pipelined 204", (204, b""), response(reader)[:2])
        check("pipelined chunks", (200, b"part\n" * 3), response(reader)[:2])
        check("pipelined body", (200, b"abc"), response(reader)[:2])
        check("pipelined last", (200, b"ok"), response(reader)[:2])
        ended("Connection: close", reader)
    data = os.urandom(12000000)
    with server.connect(timeout=60) as sock:
        reader = Reader(sock)
        sock.sendall(get("/echo", "POST", body=data))
        time.sleep(0.3)  # the server meets a full socket
        status, body, _ = response(reader)
        check("large body both ways", (200, True), (status, body == data))
        sock.sendall(b"POST /echo HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: chunked\r\n\r\n"
                     + b"".join(b"3e8\r\n" + data[i:i + 1000] + b"\r\n"
                                for i in range(0, 100000, 1000)) + b"0\r\n\r\n")
        check("chunked request", True, response(reader)[1] == data[:100000])
    with server.connect() as sock:
        for byte in get("/echo", "POST", body=b"one byte records", close=True):
            sock.sendall(bytes([byte]))
        check("records of one byte", (200, b"one byte records"), response(Reader(sock))[:2])
    with server.connect() as sock:
        reader = Reader(sock)
        sock.sendall(get("/file"))
        status, body, headers = response(reader)
        served = Path(folder, "served.txt").read_bytes()
        check("replyFile", (200, True), (status, body == served))
        sock.sendall(get("/file", fields="Range: bytes=100000-100009\r\n"))
        check("replyFile: range", (206, served[100000:100010]), response(reader)[:2])
    with server.connect() as sock:
        reader = Reader(sock)
        sock.sendall(get("/ws", fields="Connection: Upgrade\r\nUpgrade: echo\r\n"))
        check("upgrade", 101, response(reader)[0])
        sock.sendall(data[:300000])
        check("upgraded: bytes over TLS", True, reader.take(300000) == data[:300000])
    with server.connect() as sock:
        sock.sendall(get("/cut"))
        reader = Reader(sock)
        try:
            while reader.more():
                pass
            FAILURES.append("a cut off response ends like a whole one")
        except ssl.SSLEOFError:
            pass
        check("cut: no last chunk", False, reader.buffer.endswith(b"0\r\n\r\n"))
    server.alive("after the panic")


def streamed(command, folder):
    with Server(command, folder, stream=True) as server:
        with server.connect(timeout=60) as sock:
            reader = Reader(sock)
            sock.sendall(get("/count", "POST", body=bytes(5000000)))
            check("streamBodies", (200, b"5000000"), response(reader)[:2])
            sock.sendall(b"POST /count HTTP/1.1\r\nHost: a\r\nContent-Length: 100\r\n\r\nhalf")
        server.alive("a body cut off by the client")


def protocols(server, folder):
    def context(**settings):
        made = trusting(Path(folder, "ca.pem"))
        for name, value in settings.items():
            setattr(made, name, value)
        return made

    with server.connect(context(maximum_version=ssl.TLSVersion.TLSv1_2)) as sock:
        check("TLS 1.2", "TLSv1.2", sock.version())
        sock.sendall(get("/", close=True))
        reader = Reader(sock)
        check("TLS 1.2: answer", b"ok", response(reader)[1])
        ended("TLS 1.2", reader)
    old = context()
    old.set_ciphers("DEFAULT:@SECLEVEL=0")
    old.minimum_version = old.maximum_version = ssl.TLSVersion.TLSv1_1
    try:
        server.connect(old).close()
        FAILURES.append("TLS 1.1 is accepted")
    except (ssl.SSLError, ConnectionError):
        pass
    for offered, chosen in ((["h2", "http/1.1"], "http/1.1"), (["http/1.1"], "http/1.1")):
        offer = context()
        offer.set_alpn_protocols(offered)
        with server.connect(offer) as sock:
            check("ALPN %s" % offered, chosen, sock.selected_alpn_protocol())
    offer = context()
    offer.set_alpn_protocols(["h2"])
    try:
        server.connect(offer).close()
        FAILURES.append("ALPN h2 alone is accepted")
    except (ssl.SSLError, ConnectionError):
        pass
    with server.tcp() as sock:
        sock.sendall(get("/"))
        check("plain HTTP gets no HTTP", False, refused(sock).startswith(b"HTTP/"))
    with server.tcp() as sock:
        sock.sendall(os.urandom(2000))
        refused(sock)
    server.alive("after wrong protocols")


def client(command, folder, server):
    done = subprocess.run(command + ["get", "https://localhost:%d/" % server.port,
                                     str(Path(folder, "ca.pem"))],
                          capture_output=True, text=True, timeout=60)
    check("our own client", "200 ok\n", done.stdout)


def chain(command, folder):
    make_ca(folder, "root")
    openssl(folder, "req", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes",
            "-keyout", "middle.key", "-out", "middle.csr", "-subj", "/CN=middle")
    Path(folder, "middle.ext").write_text("basicConstraints=critical,CA:TRUE\n"
                                          "keyUsage=critical,keyCertSign\n")
    openssl(folder, "x509", "-req", "-in", "middle.csr", "-CA", "root.pem", "-CAkey", "root.key",
            "-CAcreateserial", "-out", "middle.pem", "-days", "2", "-extfile", "middle.ext")
    openssl(folder, "req", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes",
            "-keyout", "chain.key", "-out", "leaf.csr", "-subj", "/CN=leaf")
    Path(folder, "leaf.ext").write_text("subjectAltName=DNS:localhost\n")
    openssl(folder, "x509", "-req", "-in", "leaf.csr", "-CA", "middle.pem", "-CAkey",
            "middle.key", "-CAcreateserial", "-out", "leaf.pem", "-days", "2", "-extfile",
            "leaf.ext")
    Path(folder, "chain.pem").write_bytes(Path(folder, "leaf.pem").read_bytes()
                                          + Path(folder, "middle.pem").read_bytes())
    with Server(command, folder, leaf="chain") as server:
        server.context = trusting(Path(folder, "root.pem"))
        server.alive("the certificates between are sent")


# ---- another certificate

def replacing(command, folder, workers):
    def names(leaf):
        return "%s %s" % (Path(folder, leaf + ".pem"), Path(folder, leaf + ".key"))

    def der(leaf):
        return ssl.PEM_cert_to_DER_cert(Path(folder, leaf + ".pem").read_text())

    with Server(command, folder, workers=workers) as server:
        def seen():
            with server.connect() as sock:
                certificate = sock.getpeercert(binary_form=True)
                sock.sendall(get("/", close=True))
                check("replace: served", b"ok", response(Reader(sock))[1])
                return certificate

        with server.connect(timeout=60) as kept, server.tcp() as waiting:
            reader = Reader(kept)

            def change(files):
                kept.sendall(get("/certificate", "POST", body=files.encode()))
                return response(reader)[1]

            # a handshake under way: the server has the first bytes and owes its answer
            incoming, outgoing = ssl.MemoryBIO(), ssl.MemoryBIO()
            late = server.context.wrap_bio(incoming, outgoing, server_hostname="localhost")
            try:
                late.do_handshake()
            except ssl.SSLWantReadError:
                pass
            first = outgoing.read()
            waiting.sendall(first[:10])
            time.sleep(0.3)
            check("the first certificate", der("good"), seen())
            check("replaced", b"set", change(names("name-only")))
            check("new connections get the new one", der("name-only"), seen())
            waiting.sendall(first[10:])
            while True:
                try:
                    late.do_handshake()
                    break
                except ssl.SSLWantReadError:
                    waiting.sendall(outgoing.read())
                    incoming.write(waiting.recv(65536))
            check("a handshake under way keeps the old one", der("good"), late.getpeercert(True))
            for name, files, part in (
                    ("another's key", "%s %s" % (Path(folder, "good.pem"),
                                                 Path(folder, "other.key")), b"is not the key"),
                    ("junk", "%s %s" % (Path(folder, "served.txt"), Path(folder, "good.key")),
                     b"holds no certificate"),
                    ("empty", "none none", b"holds no certificate")):
                said = change(files)
                check("refused: " + name, True,
                      said.startswith(b"InvalidArgument: setCertificate: ") and part in said)
            check("after a refusal the last good one", der("name-only"), seen())

            stop = threading.Event()

            def load():
                served = 0
                while not stop.is_set():
                    seen()
                    served += 1
                return served

            with ThreadPoolExecutor(8) as pool:
                jobs = [pool.submit(load) for _ in range(8)]
                for turn in range(100):
                    leaf = "good" if turn % 2 else "name-only"
                    check("change %d" % turn, b"set", change(names(leaf)))
                stop.set()
                check("served under load", True, sum(job.result() for job in jobs) > 8)
            check("the last one", der("good"), seen())
            kept.sendall(get("/"))
            check("the open connection lived through it all", b"ok", response(reader)[1])
            kept.sendall(get("/closed", "POST", body=names("good").encode()))
            check("closed server", b"setCertificate: the server is closed", response(reader)[1])
    done = subprocess.run(command + ["plain", str(Path(folder, "good.pem")),
                                     str(Path(folder, "good.key"))],
                          capture_output=True, text=True, timeout=60)
    check("plain server", "setCertificate: the server speaks plain HTTP\n", done.stdout)


# ---- hostile and busy clients

def hello():
    """The first flight of a client, as bytes."""
    incoming, outgoing = ssl.MemoryBIO(), ssl.MemoryBIO()
    session = ssl.create_default_context().wrap_bio(incoming, outgoing,
                                                    server_hostname="localhost")
    try:
        session.do_handshake()
    except ssl.SSLWantReadError:
        pass
    return outgoing.read()


def handshakes(command, folder):
    with Server(command, folder, timeout=1500) as server:
        for name, pieces in (("silent", []), ("half", [hello()[:100]]),
                             ("half a record header", [b"\x16\x03"])):
            started = time.monotonic()
            with server.tcp() as sock:
                for piece in pieces:
                    sock.sendall(piece)
                server.alive("while a handshake is " + name)
                refused(sock)
            taken = time.monotonic() - started
            check(name + " handshake ends by the time limit (%.1f s)" % taken, True,
                  1.2 < taken < 10)
        started = time.monotonic()
        with server.tcp() as sock:  # dripping: the limit is for the whole
            try:
                for byte in hello():
                    sock.sendall(bytes([byte]))
                    time.sleep(0.05)
                    if time.monotonic() - started > 10:
                        FAILURES.append("a dripping handshake is never ended")
                        break
            except ConnectionError:
                pass
        for count in (1, 10, 200):  # the client leaves in the middle
            sock = server.tcp()
            sock.sendall(hello()[:count])
            sock.close()
        for _ in range(20):
            sock = server.connect()
            sock.sendall(get("/big?3000000"))
            sock.recv(100)
            sock.close()
        server.alive("after clients that left")
    with Server(command, folder, connections=1, timeout=1500) as server:
        with server.tcp() as sock:
            time.sleep(0.2)
            started = time.monotonic()
            server.alive("one connection at most")
            check("a handshake counts as a connection", True, time.monotonic() - started > 0.8)
            refused(sock)


def closing(command, folder):
    with Server(command, folder) as server:
        with server.tcp() as silent, server.tcp() as half:
            half.sendall(hello()[:50])
            with server.connect() as sock:
                reader = Reader(sock)
                sock.sendall(get("/stop"))
                check("stop", b"stopping", response(reader)[1])
                ended("stop", reader)
            refused(silent)
            refused(half)
        try:
            server.process.wait(timeout=20)
            check("the program ends with handshakes open", 0, server.process.returncode)
        except subprocess.TimeoutExpired:
            FAILURES.append("the program does not end after close()")


def busy(command, folder, workers):
    with Server(command, folder, workers=workers) as server:
        def one(number):
            with server.connect(timeout=60) as sock:
                body = str(number).encode() * 1000
                sock.sendall(get("/echo", "POST", body=body, close=True))
                reader = Reader(sock)
                good = response(reader)[1] == body
                ended("busy", reader)
                return good

        with ThreadPoolExecutor(64) as pool:
            check("%d workers: 200 clients" % workers, 200, sum(pool.map(one, range(200))))

        def held():
            status = Path("/proc/%d/status" % server.process.pid).read_text()
            resident = int(status.split("VmRSS:")[1].split()[0])
            return len(os.listdir("/proc/%d/fd" % server.process.pid)), resident

        def churn(count):
            for turn in range(count):
                if turn % 3 == 0:
                    server.tcp().close()
                else:
                    one(turn)

        churn(600)
        time.sleep(1)
        before = held()
        churn(1500)
        time.sleep(1)
        after = held()
        check("%d workers: descriptors %d -> %d" % (workers, before[0], after[0]), True,
              after[0] <= before[0] + 2)
        check("%d workers: resident KiB %d -> %d" % (workers, before[1], after[1]), True,
              after[1] < before[1] + 8000)


def main():
    if not shutil.which("openssl"):
        print("https server tests: skipped, there is no openssl command")
        return 77
    saqut = str(Path(sys.argv[1]).resolve())
    work = tempfile.mkdtemp(prefix="saqut-https-server-")
    try:
        folder = str(Path(work, "certificates"))
        Path(folder).mkdir()
        make_certificates(folder)
        Path(folder, "served.txt").write_bytes(os.urandom(150000).hex().encode())
        source = Path(work, "server.sqt")
        source.write_text(SERVER)
        built = str(Path(work, "server"))
        done = subprocess.run([saqut, "build", str(source), "-o", built], capture_output=True,
                              timeout=300, cwd=work)
        if done.returncode != 0:
            print(done.stderr.decode())
            return 1
        done = subprocess.run([saqut, "check", str(source)], capture_output=True, timeout=300)
        check("the server is clean", (0, b""), (done.returncode, done.stderr))
        probe = subprocess.run([built, "serve", "-", "junk", "1", "1", "0", "-"],
                               capture_output=True, text=True, timeout=60)
        if "cannot load the C library" in probe.stdout:
            print("https server tests: skipped, libssl is not installed")
            return 77
        command = [built]
        if os.environ.get("SAQUT_COMPILER_MUTATE"):  # a built program has no mutations
            command = [saqut, "run", str(source), "--"]

        def step(name, case, *arguments):
            started = time.monotonic()
            try:
                case(*arguments)
            except Exception as failure:  # one broken case must not hide the others
                FAILURES.append("%s: %r" % (name, failure)[:600])
            print("https server tests: %s, %.1f s" % (name, time.monotonic() - started),
                  flush=True)

        def served():
            with Server(command, folder) as server:
                for case in (requests, protocols):
                    step(case.__name__, case, server, folder)
                step("client", client, command, folder, server)

        step("startup", startup, command, folder)
        step("served", served)
        for case in (streamed, chain, handshakes, closing):
            step(case.__name__, case, command, folder)
        for workers in (1, 4):
            step("busy %d" % workers, busy, command, folder, workers)

        for workers in (1, 4):
            step("replacing %d" % workers, replacing, command, folder, workers)

        def under_run():
            with Server([saqut, "run", str(source), "--"], folder) as server:
                server.alive("run")

        step("run", under_run)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    for failure in FAILURES:
        print("  [FAIL] https server: " + failure)
    print("https server tests: %d failed" % len(FAILURES))
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
