#!/usr/bin/env python3
#!/usr/bin/env python3
"""HTTPS of the client of "http" (docs/research/https.md) against TLS servers of this file on
127.0.0.1, with certificates made here that live for one run. Nothing leaves the machine. Exit 77
when there is no OpenSSL to test with. Stops only processes started here.
usage: tests/https.py <saqut>
"""
import os
import shutil
import socket
import socketserver
import ssl
import subprocess
import sys
import tempfile
import threading
import time
import warnings
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

warnings.filterwarnings("ignore", category=DeprecationWarning)  # the old TLS versions

FAILURES = []

CLIENT = r"""
import { httpFetch, httpOpen, HttpFetch, HttpHeader, HttpResponse, HttpIncoming } from "http";
import { sleep } from "thread";
import { args } from "sys";
import { readFile } from "fs";

void show(request : HttpFetch) {
    let response : HttpResponse = httpFetch(request) catch e {
        print("error: " + e.type.toString() + ": " + e.message);
        return;
    };
    let text : string = response.status.toString() + " " + response.body.length.toString();
    if (response.body.length < 2000) {
        text = text + " " + (response.body as string);
    }
    print(text);
}

void stream(request : HttpFetch, max : int) {
    let incoming : HttpIncoming = httpOpen(request) catch e {
        print("error: " + e.type.toString() + ": " + e.message);
        return;
    };
    let total : int = 0;
    while (true) {
        let part : byte[] = incoming.read(max) catch e {
            print("after " + total.toString() + " error: " + e.type.toString() + ": " + e.message);
            incoming.close();
            return;
        };
        if (part.isEmpty()) {
            break;
        }
        total += part.length;
    }
    incoming.close();
    incoming.close();
    print(incoming.status.toString() + " " + total.toString());
}

void half(request : HttpFetch) {
    let incoming : HttpIncoming = httpOpen(request) catch e {
        print("error: " + e.message);
        return;
    };
    let part : byte[] = incoming.read(10) catch e {
        print("error: " + e.message);
        return;
    };
    print("read " + part.length.toString());
    incoming.close();
    incoming.close();
    incoming.read(10) catch e {
        print("error: " + e.type.toString() + ": " + e.message);
        return;
    };
    print("read after close");
}

void reading(incoming : HttpIncoming, done : channel<string>) {
    while (true) {
        let part : byte[] = incoming.read(1000) catch e {
            done.send("reader: error: " + e.message);
            return;
        };
        if (part.isEmpty()) {
            done.send("reader: end");
            return;
        }
    }
}

void crossed(request : HttpFetch) {
    let incoming : HttpIncoming = httpOpen(request) catch e {
        print("error: " + e.message);
        return;
    };
    let done : channel<string> = channel<string>(1);
    spawn reading(copy incoming, done);
    sleep(400);
    incoming.read(1) catch e {
        print("second reader: " + e.message);
    };
    incoming.close();
    print(done.receive() ?? "nothing");
}

void one(url : string, certificates : opt<byte[]>, done : channel<bool>) {
    let request : HttpFetch = {url = url};
    if (certificates != null) {
        let own : opt<byte[]> = copy certificates;
        request.certificates = own;
    }
    let response : HttpResponse = httpFetch(request) catch e {
        print(e.message);
        done.send(false);
        return;
    };
    done.send(response.status == 200);
}

void many(url : string, certificates : opt<byte[]>, count : int) {
    let done : channel<bool> = channel<bool>(count);
    for (let i : int = 0; i < count; i += 1) {
        spawn one(url, copy certificates, done);
    }
    let good : int = 0;
    for (let i : int = 0; i < count; i += 1) {
        if (done.receive() ?? false) {
            good += 1;
        }
    }
    print("good " + good.toString());
}

// The content of a file; a value that names none is the text itself.
byte[] pem(value : string) {
    return readFile(value) catch e {
        yield value as byte[];
    };
}

int number(text : string) {
    return int.parse(text) catch e {
        yield 0;
    };
}

int main() {
    let given : string[] = args();
    let mode : string = given[0];
    let headers : HttpHeader[] = [];
    let request : HttpFetch = {url = given[1]};
    let part : int = 65536;
    for (let i : int = 2; i + 1 < given.length; i += 2) {
        let name : string = given[i];
        let value : string = given[i + 1];
        if (name == "@cert") {
            request.certificates = pem(value);
        } else if (name == "@method") {
            request.method = value;
        } else if (name == "@body") {
            request.body = value as byte[];
        } else if (name == "@size") {
            request.body = byte.create(number(value));
        } else if (name == "@timeout") {
            request.timeout = number(value);
        } else if (name == "@redirects") {
            request.maxRedirects = number(value);
        } else if (name == "@max") {
            request.maxBody = number(value);
        } else if (name == "@part") {
            part = number(value);
        } else {
            headers.push({name = name, value = value});
        }
    }
    request.headers = headers;
    if (mode == "stream") {
        stream(request, part);
    } else if (mode == "half") {
        half(request);
    } else if (mode == "crossed") {
        crossed(request);
    } else if (mode == "many") {
        many(request.url, request.certificates, part);
    } else {
        show(request);
    }
    return 0;
}
"""

SERVER_ONLY = """
import { httpListen, HttpServer } from "http";

int main() {
    let server : HttpServer = httpListen("127.0.0.1", 0) catch e {
        print(e.message);
        return 1;
    };
    server.close();
    return 0;
}
"""


def check(name, expected, actual):
    if expected != actual:
        FAILURES.append("%s: expected %r, got %r" % (name, expected, actual))


def has(name, part, text):
    if part not in text:
        FAILURES.append("%s: expected %r in %r" % (name, part, text))


# ---- certificates

def openssl(folder, *arguments):
    subprocess.run(["openssl"] + list(arguments), cwd=folder, check=True, capture_output=True)


CA_CONFIG = """[ca]
default_ca = d
[d]
database = index
serial = serial
new_certs_dir = .
default_md = sha256
policy = p
unique_subject = no
[p]
commonName = supplied
"""


def make_key(folder, name):
    openssl(folder, "req", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes",
            "-keyout", name + ".key", "-out", name + ".csr", "-subj", "/CN=" + name)


def make_ca(folder, name):
    openssl(folder, "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1",
            "-nodes", "-keyout", name + ".key", "-out", name + ".pem", "-days", "2",
            "-subj", "/CN=" + name,
            "-addext", "keyUsage=critical,keyCertSign,cRLSign")


def make_leaf(folder, name, names, ca="ca", expired=False):
    make_key(folder, name)
    extensions = "subjectAltName=%s\nbasicConstraints=CA:FALSE\n" % names
    Path(folder, name + ".ext").write_text(extensions)
    if expired:
        Path(folder, "ca.cnf").write_text(CA_CONFIG)
        Path(folder, "index").write_text("")
        Path(folder, "serial").write_text("01\n")
        openssl(folder, "ca", "-batch", "-config", "ca.cnf", "-cert", ca + ".pem", "-keyfile",
                ca + ".key", "-in", name + ".csr", "-out", name + ".pem", "-extfile",
                name + ".ext", "-startdate", "200101000000Z", "-enddate", "200102000000Z",
                "-notext")
    else:
        openssl(folder, "x509", "-req", "-in", name + ".csr", "-CA", ca + ".pem", "-CAkey",
                ca + ".key", "-CAcreateserial", "-out", name + ".pem", "-days", "2",
                "-extfile", name + ".ext")


def make_certificates(folder):
    make_ca(folder, "ca")
    make_ca(folder, "stranger")
    good = "DNS:localhost,IP:127.0.0.1"
    make_leaf(folder, "good", good)
    make_leaf(folder, "name-only", "DNS:localhost")
    make_leaf(folder, "other", "DNS:other.example")
    make_leaf(folder, "expired", good, expired=True)
    make_leaf(folder, "unknown", good, ca="stranger")
    openssl(folder, "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1",
            "-nodes", "-keyout", "self.key", "-out", "self.pem", "-days", "2", "-subj",
            "/CN=localhost", "-addext", "subjectAltName=" + good)


# ---- servers

def answer(body=b"ok", status=b"200 OK", fields=b""):
    return b"HTTP/1.1 %s\r\n%sContent-Length: %d\r\n\r\n%s" % (status, fields, len(body), body)


def notify(sock):
    """Ends the TLS stream the proper way; the client need not answer."""
    sock.settimeout(1)
    try:
        sock.unwrap()
    except (OSError, ValueError):
        pass


class Server(socketserver.ThreadingTCPServer):
    """`script(path, head, body, socket)` answers one request over TLS (or plain)."""

    daemon_threads = True
    request_queue_size = 256

    def __init__(self, folder, script, leaf="good", versions=None, plain=False):
        self.script, self.requests, self.names, self.context = script, [], [], None
        if not plain:
            self.context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            if versions:
                self.context.set_ciphers("DEFAULT:@SECLEVEL=0")
                self.context.minimum_version, self.context.maximum_version = versions
            self.context.load_cert_chain(Path(folder, leaf + ".pem"), Path(folder, leaf + ".key"))
            self.context.sni_callback = lambda sock, name, context: self.names.append(name)
        super().__init__(("127.0.0.1", 0), Handler)
        self.port = self.server_address[1]
        scheme = "http" if plain else "https"
        self.url = "%s://127.0.0.1:%d" % (scheme, self.port)
        self.named = "%s://localhost:%d" % (scheme, self.port)
        threading.Thread(target=self.serve_forever, daemon=True).start()

    def __exit__(self, *_):
        self.shutdown()
        self.server_close()

    def handle_error(self, request, client_address):
        pass


class Handler(socketserver.BaseRequestHandler):
    def handle(self):
        sock = self.request
        sock.settimeout(30)
        if self.server.context:
            sock = self.server.context.wrap_socket(sock, server_side=True)
        data = b""
        while b"\r\n\r\n" not in data:
            part = sock.recv(65536)
            if not part:
                return
            data += part
        head, body = data.split(b"\r\n\r\n", 1)
        length = 0
        for line in head.split(b"\r\n"):
            if line.lower().startswith(b"content-length:"):
                length = int(line.split(b":")[1])
        while len(body) < length:
            part = sock.recv(1 << 20)
            if not part:
                return
            body += part
        self.server.requests.append((head, body))
        self.server.script(head.split(b" ")[1], head, body, sock)


def send(data, proper=True):
    def script(path, head, body, sock):
        sock.sendall(data)
        if proper:
            notify(sock)
    return script


class Raw:
    """A plain TCP server that treats a ClientHello as `behave` says."""

    def __init__(self, behave):
        self.socket = socket.create_server(("127.0.0.1", 0))
        self.url = "https://127.0.0.1:%d" % self.socket.getsockname()[1]
        self.behave, self.done = behave, threading.Event()
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        while True:
            try:
                sock, _ = self.socket.accept()
            except OSError:
                return
            threading.Thread(target=self.one, args=(sock,), daemon=True).start()

    def one(self, sock):
        try:
            sock.recv(65536)
            self.behave(sock, self.done)
        except OSError:
            pass
        sock.close()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.done.set()
        self.socket.close()


# ---- cases

def verification(run, folder):
    ca = str(Path(folder, "ca.pem"))
    ok = "200 2 ok\n"
    with Server(folder, send(answer())) as server:
        check("trusted by SSL_CERT_FILE, by address", ok, run("get", server.url + "/"))
        check("trusted, by name", ok, run("get", server.named + "/"))
        check("SNI: the name, none for an address", [None, "localhost"], server.names)
        check("name with a trailing dot", ok,
              run("get", "https://localhost.:%d/" % server.port))
        check("trusted by `certificates`", ok,
              run("get", server.url + "/", "@cert", ca, environment={}))
        has("not in the system's certificates", "not accepted: ",
            run("get", server.url + "/", environment={}))
        hashed = Path(folder, "hashed")
        hashed.mkdir()
        shutil.copy(ca, hashed / "ca.pem")
        openssl(folder, "rehash", str(hashed))
        check("trusted by SSL_CERT_DIR", ok,
              run("get", server.url + "/", environment={"SSL_CERT_DIR": str(hashed)}))
        has("SSL_CERT_FILE that is not there", "cannot read the certificates of SSL_CERT_FILE",
            run("get", server.url + "/", environment={"SSL_CERT_FILE": folder + "/none.pem"}))
        for bad in ("not a certificate", folder + "/good.key", "",
                    "-----BEGIN CERTIFICATE-----\nAAAA\n-----END CERTIFICATE-----\n"):
            has("`certificates` = %r" % bad, "error: InvalidArgument: ",
                run("get", server.url + "/", "@cert", bad))
        # "127.1" reaches this machine but is a name to the certificate, not the address
        has("a short address is not the address", "not accepted: ",
            run("get", "https://127.1:%d/" % server.port))
    for leaf, why in (("expired", "certificate has expired"), ("unknown", "local issuer"),
                      ("self", "self-signed"), ("other", "mismatch")):
        with Server(folder, send(answer()), leaf=leaf) as server:
            out = run("get", server.url + "/")
            has(leaf + " is refused (address)", "not accepted: ", out)
            out = run("get", server.named + "/")
            has(leaf + " is refused (name)", why, out)
            check(leaf + ": no request was sent", [], server.requests)
    with Server(folder, send(answer()), leaf="self") as server:
        check("own certificate, given", ok,
              run("get", server.url + "/", "@cert", str(Path(folder, "self.pem"))))
    with Server(folder, send(answer()), leaf="other") as server:
        has("a given certificate does not excuse the name", "mismatch",
            run("get", server.named + "/", "@cert", ca))
    with Server(folder, send(answer()), leaf="name-only") as server:
        check("name certificate, by name", ok, run("get", server.named + "/"))
        has("name certificate, by address", "IP address mismatch", run("get", server.url + "/"))
    for version, accepted in ((ssl.TLSVersion.TLSv1, False), (ssl.TLSVersion.TLSv1_1, False),
                              (ssl.TLSVersion.TLSv1_2, True), (ssl.TLSVersion.TLSv1_3, True)):
        with Server(folder, send(answer()), versions=(version, version)) as server:
            out = run("get", server.url + "/")
            if accepted:
                check(version.name, ok, out)
            else:
                has(version.name + " is refused", "TLS handshake failed", out)
                check(version.name + ": no request was sent", [], server.requests)
    with Raw(lambda sock, done: sock.sendall(b"HTTP/1.1 400 Bad Request\r\n\r\n")) as raw:
        has("a server that does not speak TLS", "TLS handshake failed", run("get", raw.url + "/"))


def cut(run, folder):
    cut_off = "close_notify"
    head = b"HTTP/1.1 200 OK\r\n"
    cases = (  # name, what is sent, whether close_notify follows, the outcome
        ("in the header section", head + b"Content-Le", False, cut_off),
        ("in the header section, ended properly", head + b"Content-Le", True, "error: InvalidData"),
        ("nothing", b"", False, cut_off),
        ("in a body with a length", head + b"Content-Length: 9\r\n\r\nabc", False, cut_off),
        ("in a body with a length, properly", head + b"Content-Length: 9\r\n\r\nabc", True,
         "error: InvalidData"),
        ("in a chunked body", head + b"Transfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n", False,
         cut_off),
        ("a body that ends with the stream", head + b"\r\nabc", False, cut_off),
        ("a body that ends with the stream, properly", head + b"\r\nabc", True, "200 3 abc\n"),
        ("a whole body with a length", answer(b"abc"), False, "200 3 abc\n"),
        ("a whole chunked body",
         head + b"Transfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n0\r\n\r\n", False, "200 3 abc\n"),
    )
    for name, data, proper, outcome in cases:
        with Server(folder, send(data, proper)) as server:
            has("cut " + name, outcome, run("get", server.url + "/"))
            if name == "a body that ends with the stream":
                has("cut, read in parts", "after 3 error: ConnectionFailed: ",
                    run("stream", server.url + "/"))
    with Raw(lambda sock, done: None) as raw:
        has("closed during the handshake", "during the TLS handshake", run("get", raw.url + "/"))
    with Raw(lambda sock, done: sock.sendall(b"\x16\x03\x03\x40\x00\x02\x00")) as raw:
        has("cut inside a handshake record", "during the TLS handshake", run("get", raw.url + "/"))


def pieces(run, folder):
    def bytewise(path, head, body, sock):
        for byte in answer(b"one byte at a time"):
            sock.sendall(bytes([byte]))
        notify(sock)

    with Server(folder, bytewise) as server:
        check("one byte per record", "200 18 one byte at a time\n", run("get", server.url + "/"))
        check("one byte per record, in parts", "200 18\n",
              run("stream", server.url + "/", "@part", 1))
    big = b"x" * (50 << 20)
    with Server(folder, send(answer(big))) as server:
        check("50 MB", "200 %d\n" % len(big),
              run("get", server.url + "/", "@max", 60 << 20, "@timeout", 60000))
        check("50 MB in parts", "200 %d\n" % len(big), run("stream", server.url + "/"))
        has("above maxBody", "error: LimitReached: ", run("get", server.url + "/"))
    with Server(folder, send(b"HTTP/1.1 200 OK\r\n\r\n" + b"y" * (20 << 20))) as server:
        has("above maxBody, ends with the stream", "error: LimitReached: ",
            run("get", server.url + "/"))

    def echo(path, head, body, sock):
        sock.sendall(answer(b"%d" % len(body)))
        notify(sock)

    with Server(folder, echo) as server:
        check("5 MB upload", "200 7 5242880\n",
              run("get", server.url + "/", "@method", "PUT", "@size", 5 << 20))
    with Server(folder, send(b"HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\n")) as server:
        check("HEAD", "200 0 \n", run("get", server.url + "/", "@method", "HEAD"))
    with Server(folder, send(answer())) as server:
        for workers in ({}, {"SAQUT_WORKERS": "1"}):
            check("200 at once %r" % workers, "good 200\n",
                  run("many", server.url + "/", "@part", 200, environment=dict(
                      workers, SSL_CERT_FILE=str(Path(folder, "ca.pem")))))
        check("200 at once, own certificates", "good 200\n",
              run("many", server.url + "/", "@part", 200, "@cert", str(Path(folder, "ca.pem"))))


def redirects(run, folder):
    secrets = ("Authorization", "Basic x", "Cookie", "a=1", "X-Keep", "1")

    def kept(server):
        head = server.requests[-1][0]
        return [name for name in (b"Authorization", b"Cookie", b"X-Keep") if name + b":" in head]

    everything = [b"Authorization", b"Cookie", b"X-Keep"]
    target = {}

    def moving(path, head, body, sock):
        if path == b"/here":
            sock.sendall(answer(status=b"302 F", fields=b"Location: /there\r\n"))
        elif path == b"/there":
            sock.sendall(answer(b"there"))
        else:
            sock.sendall(answer(status=b"307 T", fields=b"Location: %s\r\n" % target[b"to"]))
        notify(sock)

    with Server(folder, moving) as first, Server(folder, moving) as second, \
            Server(folder, send(answer(b"plain"), False), plain=True) as plain:
        check("https to the same place", "200 5 there\n", run("get", first.url + "/here", *secrets))
        check("same place: kept", everything, kept(first))
        target[b"to"] = (second.url + "/there").encode()
        check("https to another port", "200 5 there\n", run("get", first.url + "/go", *secrets))
        check("another port: secrets dropped", [b"X-Keep"], kept(second))
        target[b"to"] = (second.named + "/there").encode()
        check("https to another name", "200 5 there\n", run("get", first.url + "/go", *secrets))
        check("another name: secrets dropped", [b"X-Keep"], kept(second))
        target[b"to"] = (plain.url + "/x").encode()
        has("https to http is not followed", "redirected from https:// to http://",
            run("get", first.url + "/go", *secrets))
        check("nothing went to the plain server", [], plain.requests)
        check("no redirects: given back", "307 2 ok\n",
              run("get", first.url + "/go", "@redirects", 0))
        with Server(folder, moving, plain=True) as start:
            target[b"to"] = (first.url + "/there").encode()
            check("http to https", "200 5 there\n", run("get", start.url + "/go", *secrets))
            check("http to https: secrets dropped", [b"X-Keep"], kept(first))
        target[b"to"] = (first.url + "/loop").encode()
        has("a loop ends", "error: LimitReached: ", run("get", first.url + "/go"))
    # the same host and port, the other scheme: still another place
    with Both(folder) as both:
        check("http to https on one port", "200 2 ok\n", run("get", both.url + "/go", *secrets))
        check("scheme change: secrets dropped", [b"X-Keep"],
              [name for name in (b"Authorization", b"Cookie", b"X-Keep")
               if name + b":" in both.last])


class Both:
    """One port that speaks plain HTTP and TLS: the plain side redirects to the TLS side."""

    def __init__(self, folder):
        self.context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.context.load_cert_chain(Path(folder, "good.pem"), Path(folder, "good.key"))
        self.socket = socket.create_server(("127.0.0.1", 0))
        self.port = self.socket.getsockname()[1]
        self.url = "http://127.0.0.1:%d" % self.port
        self.last = b""
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        while True:
            try:
                sock, _ = self.socket.accept()
            except OSError:
                return
            if sock.recv(1, socket.MSG_PEEK) == b"\x16":
                sock = self.context.wrap_socket(sock, server_side=True)
                self.last = sock.recv(65536)
                sock.sendall(answer())
                notify(sock)
            else:
                sock.recv(65536)
                sock.sendall(answer(status=b"302 F", fields=b"Location: https://127.0.0.1:%d/\r\n"
                                    % self.port))
            sock.close()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.socket.close()


def times(run, folder):
    def timed(name, *arguments):
        begin = time.monotonic()
        out = run(*arguments)
        has(name, "TimedOut: ", out)
        check(name + ": in time", True, time.monotonic() - begin < 8)

    def silent(sock, done):
        done.wait(20)

    def trickle(sock, done):
        sock.sendall(b"\x16\x03\x03\x40\x00")
        while not done.wait(0.1):
            sock.sendall(b"\x00")

    for name, behave in (("handshake: silent", silent), ("handshake: a byte at a time", trickle)):
        with Raw(behave) as raw:
            timed(name, "get", raw.url + "/", "@timeout", 1000)

    release = threading.Event()

    def stall(data):
        def script(path, head, body, sock):
            sock.sendall(data)
            release.wait(20)
        return script

    def forever(line):
        def script(path, head, body, sock):
            sock.sendall(b"HTTP/1.1 200 OK\r\n")
            while not release.is_set():
                sock.sendall(line)
        return script

    start = b"HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\n" + b"z" * 20
    with Server(folder, stall(b"HTTP/1.1 200 OK\r\n")) as server:
        timed("header section stalls", "get", server.url + "/", "@timeout", 1000)
    with Server(folder, stall(start)) as server:
        timed("body stalls", "get", server.url + "/", "@timeout", 1000)
        timed("body stalls, read in parts", "stream", server.url + "/", "@timeout", 1000)
        check("close half way", "read 10\nerror: Closed: ", run("half", server.url + "/")[:23])
        out = run("crossed", server.url + "/", "@timeout", 20000)
        has("two readers of one response", "second reader: read ", out)
        has("two readers: why", "another thread is reading", out)
        has("close from another thread", "reader: error: ", out)
    with Server(folder, forever(b"X-A: " + b"a" * 1000 + b"\r\n")) as server:
        has("a header section without end", "error: InvalidData: ",
            run("get", server.url + "/", "@timeout", 5000))
    with Server(folder, forever(b"HTTP/1.1 100 Continue\r\n\r\n")) as server:
        has("interim responses without end", "error: ",
            run("get", server.url + "/", "@timeout", 2000))
    release.set()


def command(arguments, environment, work):
    return subprocess.run(arguments, capture_output=True, timeout=300, env=environment, cwd=work)


def libraries(saqut, work, folder, built):
    """What `build` lists, and a machine without OpenSSL (a root of glibc and the program)."""
    plain = dict(os.environ)
    server = Path(work, "server.sqt")
    server.write_text(SERVER_ONLY)
    done = command([saqut, "build", str(server), "-o", str(Path(work, "server"))], plain, work)
    check("a server alone: builds", 0, done.returncode)
    check("a server alone: no library", False, b"libssl" in done.stdout + done.stderr)
    done = command([saqut, "build", str(Path(work, "client.sqt")), "-o", str(Path(work, "again"))],
                   plain, work)
    has("a client: the library is listed", b"optional at run time: libssl.so.3 or libssl.so.4, "
        b"with the libcrypto", done.stdout + done.stderr)

    if not shutil.which("bwrap"):
        print("https tests: bwrap is missing, no check without OpenSSL")
        return
    needed = subprocess.run(["ldd", str(built)], capture_output=True, text=True).stdout
    if "libasan" in needed:
        return  # a sanitizer build needs more than glibc
    libc = next(line.split()[2] for line in needed.splitlines() if "libc.so.6" in line)
    libm = os.path.join(os.path.dirname(libc), "libm.so.6")
    with Server(folder, send(answer())) as tls, \
            Server(folder, send(answer(), False), plain=True) as http:
        def alone(url):
            return subprocess.run(
                ["bwrap", "--die-with-parent", "--clearenv", "--ro-bind",
                 os.path.realpath("/lib64/ld-linux-x86-64.so.2"), "/lib64/ld-linux-x86-64.so.2",
                 "--ro-bind", libc, "/usr/lib/libc.so.6", "--ro-bind", libm, "/usr/lib/libm.so.6",
                 "--setenv", "LD_LIBRARY_PATH", "/usr/lib", "--ro-bind", str(built), "/client",
                 "--proc", "/proc", "--dev", "/dev", "/client", "get", url],
                capture_output=True, text=True, timeout=60)
        probe = alone(http.url + "/")
        if probe.returncode != 0 and "bwrap:" in probe.stderr:
            print("https tests: bwrap cannot be used here, no check without OpenSSL")
            return
        check("without OpenSSL: http works", "200 2 ok\n", probe.stdout)
        out = alone(tls.url + "/").stdout
        has("without OpenSSL: https is an error", "error: NotFound: ", out)
        has("without OpenSSL: the library is named", "libssl.so.3", out)


def main():
    if not shutil.which("openssl"):
        print("https tests: skipped, there is no openssl command")
        return 77
    saqut = str(Path(sys.argv[1]).resolve())
    work = tempfile.mkdtemp(prefix="saqut-https-")
    try:
        folder = str(Path(work, "certificates"))
        Path(folder).mkdir()
        make_certificates(folder)
        source = Path(work, "client.sqt")
        source.write_text(CLIENT)
        built = Path(work, "client")
        base = {key: value for key, value in os.environ.items()
                if not key.startswith(("SSL_CERT", "SAQUT_WORKERS"))}
        done = command([saqut, "build", str(source), "-o", str(built)], base, work)
        if done.returncode != 0:
            print(done.stderr.decode())
            return 1
        done = command([saqut, "check", str(source)], base, work)
        check("the client is clean", (0, b""), (done.returncode, done.stderr))

        def runner(prefix):
            def run(*arguments, environment=None):
                if environment is None:
                    environment = {"SSL_CERT_FILE": str(Path(folder, "ca.pem"))}
                made = command(prefix + [str(a) for a in arguments], dict(base, **environment),
                               work)
                check("client exit " + str(arguments)[:80], (0, b""),
                      (made.returncode, made.stderr[-2000:]))
                return made.stdout.decode("utf-8", "replace")
            return run

        mutated = os.environ.get("SAQUT_COMPILER_MUTATE")  # a built program has no mutations
        run = runner([saqut, "run", str(source), "--"] if mutated else [str(built)])
        probe = subprocess.run([str(built), "get", "https://127.0.0.1:1/"], capture_output=True,
                               text=True, timeout=60, env=base)
        if "cannot load the C library" in probe.stdout:
            print("https tests: skipped, libssl is not installed")
            return 77
        with ThreadPoolExecutor(3) as pool:
            jobs = [pool.submit(case, run, folder)
                    for case in (verification, cut, pieces, redirects, times)]
            for job in jobs:
                job.result()
        under = runner([saqut, "run", str(source), "--"])
        with Server(folder, send(answer())) as server:
            check("run", "200 2 ok\n", under("get", server.url + "/"))
            check("run: 50 threads", "good 50\n", under("many", server.url + "/", "@part", 50))
        with Server(folder, send(answer()), leaf="unknown") as server:
            has("run: unknown CA", "not accepted: ", under("get", server.url + "/"))
        libraries(saqut, work, folder, built)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    for failure in FAILURES:
        print("  [FAIL] https: " + failure)
    print("https tests: %d failed" % len(FAILURES))
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
