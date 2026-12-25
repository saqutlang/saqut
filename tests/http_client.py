"""The client half of "http" against servers of its own over 127.0.0.1: a program written in saQut
fetches, this file answers with the exact bytes a case wants. Part of tests/http.py."""
import os
import socket
import socketserver
import subprocess
import threading
import time
from pathlib import Path

CLIENT = r"""
import { httpFetch, httpOpen, headerValue, HttpFetch, HttpHeader, HttpResponse,
         HttpIncoming } from "http";
import { openWrite, File } from "fs";
import { sleep } from "thread";
import { args } from "sys";

void show(response : HttpResponse) {
    let extra : string = headerValue(response.headers, "X-Seen") ?? "";
    print(response.status.toString() + " " + extra + " " + response.body.length.toString());
    print(response.body as string);
}

void fetch(request : HttpFetch) {
    let response : HttpResponse = httpFetch(request) catch e {
        print("error: " + e.message);
        return;
    };
    show(response);
}

Result<void> download(url : string, path : string) {
    let fetch : HttpFetch = {url = url};
    let incoming : HttpIncoming = httpOpen(fetch)?;
    let file : File = openWrite(path)?;
    let total : long = 0;
    while (true) {
        let part : byte[] = incoming.read(65536)?;
        if (part.isEmpty()) {
            break;
        }
        file.write(part)?;
        total += part.length as long;
    }
    file.close();
    incoming.close();
    incoming.close();
    print(incoming.status.toString() + " " + total.toString());
    incoming.read(1) catch e {
        print("error: " + e.message);
        return;
    };
    return;
}

int main() {
    let given : string[] = args();
    let mode : string = given[0];
    if (mode == "download") {
        download(given[1], given[2]) catch e {
            print("error: " + e.message);
        };
    } else if (mode == "several") {
        for (let i : int = 1; i < given.length; i += 2) {
            let body : byte[] = [];
            let request : HttpFetch = {url = given[i + 1], method = given[i], body = body};
            fetch(request);
            sleep(150);
        }
    } else {
        let headers : HttpHeader[] = [];
        let body : byte[] = [];
        let request : HttpFetch = {url = given[1], method = mode};
        for (let i : int = 2; i + 1 < given.length; i += 2) {
            let name : string = given[i];
            let value : string = given[i + 1];
            if (name == "@body") {
                request.body = value as byte[];
            } else if (name == "@timeout") {
                request.timeout = int.parse(value) catch e {
                    yield 0;
                };
            } else if (name == "@redirects") {
                request.maxRedirects = int.parse(value) catch e {
                    yield 0;
                };
            } else if (name == "@max") {
                request.maxBody = int.parse(value) catch e {
                    yield 0;
                };
            } else {
                headers.push({name = name, value = value.replace("\\r", "\r").replace("\\n", "\n")});
            }
        }
        request.headers = headers;
        fetch(request);
    }
    return 0;
}
"""


def answer(body=b"ok", status=b"200 OK", fields=b""):
    return b"HTTP/1.1 %s\r\n%sContent-Length: %d\r\n\r\n%s" % (status, fields, len(body), body)


class Peer(socketserver.ThreadingTCPServer):
    """A server whose answers are a function of the request: bytes, or (bytes, then close)."""

    daemon_threads = True

    def __init__(self, script):
        self.script, self.requests, self.connections = script, [], 0
        super().__init__(("127.0.0.1", 0), Handler)
        self.url = "http://127.0.0.1:%d" % self.server_address[1]
        threading.Thread(target=self.serve_forever, daemon=True).start()

    def __exit__(self, *_):
        self.shutdown()
        self.server_close()

    def handle_error(self, request, client_address):
        pass


class Handler(socketserver.BaseRequestHandler):
    def handle(self):
        self.server.connections += 1
        data = b""
        while True:
            while b"\r\n\r\n" not in data:
                part = self.request.recv(65536)
                if not part:
                    return
                data += part
            head, data = data.split(b"\r\n\r\n", 1)
            length = 0
            for line in head.split(b"\r\n"):
                if line.lower().startswith(b"content-length:"):
                    length = int(line.split(b":")[1])
            while len(data) < length:
                part = self.request.recv(65536)
                if not part:
                    return
                data += part
            body, data = data[:length], data[length:]
            self.server.requests.append((head, body))
            made = self.server.script(head.split(b" ")[0], head.split(b" ")[1], head, body)
            close = isinstance(made, tuple)
            if close:
                made = made[0]
            if callable(made):
                made(self.request)
            else:
                self.request.sendall(made)
            if close:
                return


def run_clients(command, work, check):
    def run(*arguments, environment=None):
        done = subprocess.run(command + [str(a) for a in arguments], capture_output=True,
                              timeout=120, env=dict(os.environ, **(environment or {})))
        check("client exit " + str(arguments)[:80], (0, b""), (done.returncode, done.stderr))
        return done.stdout.decode("utf-8", "replace")

    basic(run, check)
    broken(run, check)
    redirects(run, check)
    connections(run, check)
    limits(run, work, check)


def basic(run, check):
    def script(method, path, head, body):
        if path == b"/chunked":
            return (b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n"
                    b"2;x=y\r\nde\r\n0\r\nX-Trailer: 1\r\n\r\n")
        if path == b"/close":
            return (b"HTTP/1.1 200 OK\r\n\r\nuntil the end",)
        if path == b"/old":
            return (b"HTTP/1.0 200 OK\r\n\r\nold",)
        if path == b"/continue":
            return (b"HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 103 Early Hints\r\nX-Seen: no\r\n\r\n"
                    + answer(b"after"))
        if path in (b"/204", b"/304"):
            return b"HTTP/1.1 %s X\r\nContent-Length: 9\r\n\r\n" % path[1:]
        if method == b"HEAD":
            return b"HTTP/1.1 200 OK\r\nContent-Length: 1000\r\nX-Seen: head\r\n\r\n"
        return answer(method + b" " + path + b" " + body, fields=b"X-Seen: yes\r\n")

    with Peer(script) as peer:
        url = peer.url
        check("get", "200 yes 11\nGET /a?b=1 \n", run("GET", url + "/a?b=1#f"))
        check("post", "200 yes 13\nPOST /p hello\n",
              run("POST", url + "/p", "X-A", "1", "@body", "hello"))
        head = peer.requests[-1][0].split(b"\r\n")
        check("post: what was sent",
              [b"POST /p HTTP/1.1", b"Host: 127.0.0.1:%d" % peer.server_address[1],
               b"Connection: keep-alive", b"X-A: 1", b"Content-Length: 5"], head)
        check("no path", "200 yes 6\nGET / \n", run("GET", url))
        check("empty post says its length", "200 yes 8\nPOST /e \n", run("POST", url + "/e"))
        check("empty post: length", True, b"Content-Length: 0" in peer.requests[-1][0])
        check("chunked", "200  5\nabcde\n", run("GET", url + "/chunked"))
        check("close delimited", "200  13\nuntil the end\n", run("GET", url + "/close"))
        check("1.0", "200  3\nold\n", run("GET", url + "/old"))
        check("interim", "200  5\nafter\n", run("GET", url + "/continue"))
        check("204", "204  0\n\n", run("GET", url + "/204"))
        check("304", "304  0\n\n", run("GET", url + "/304"))
        check("HEAD", "200 head 0\n\n", run("HEAD", url + "/x"))
        count = len(peer.requests)
        for name, value in (("Host", "x"), ("content-length", "1"), ("Connection", "close"),
                            ("Transfer-Encoding", "chunked"), ("Upgrade", "x"),
                            ("Expect", "100-continue"), ("a b", "1"), ("", "1"),
                            ("X", "a\\r\\nY: 1"), ("X", "a\\nb"), ("X", "\x01")):
            out = run("GET", url, name, value)
            check("refused header %r %r" % (name, value), True, out.startswith("error: "))
        for method in ("GE T", "CONNECT", "GET\r\n"):
            check("refused method %r" % method, True, run(method, url).startswith("error: "))
        for bad in ("https://127.0.0.1/", "ftp://127.0.0.1/", "http://u@127.0.0.1/", "nothing",
                    "http://127.0.0.1:0/", "http://127.0.0.1/a b", "http://127.0.0.1/a\r\nX: 1",
                    "http://a%20b/"):
            check("refused address %r" % bad, True, run("GET", bad).startswith("error: "))
        check("nothing of them was sent", count, len(peer.requests))
        check("https says so", True, "https is not supported" in run("GET", "https://x/"))


BROKEN = [
    b"",
    b"garbage\r\n\r\n",
    b"HTTP/2.0 200 OK\r\n\r\n",
    b"HTTP/1.1 099 X\r\n\r\n",
    b"HTTP/1.1 101 Switching Protocols\r\nUpgrade: x\r\nConnection: upgrade\r\n\r\n",
    b"HTTP/1.1 200 OK\nContent-Length: 0\n\n",
    b"HTTP/1.1 200 OK\r\nContent-Length: 4\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n",
    b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Length: 4\r\n\r\n0\r\n\r\n",
    b"HTTP/1.1 200 OK\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\nab",
    b"HTTP/1.1 200 OK\r\nContent-Length: -1\r\n\r\n",
    b"HTTP/1.1 200 OK\r\nContent-Length: 99999999999999999999\r\n\r\n",
    b"HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip, chunked\r\n\r\n0\r\n\r\n",
    b"HTTP/1.1 200 OK\r\nTransfer-Encoding: xchunked\r\n\r\n",
    b"HTTP/1.1 200 OK\r\nX: a\r\n b\r\nContent-Length: 0\r\n\r\n",
    b"HTTP/1.1 200 OK\r\nX : a\r\nContent-Length: 0\r\n\r\n",
    b"HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nshort",
    b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nab",
    b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n",
    b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n",
    # complete responses: only the limit on extensions and trailers refuses them
    b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n1;" + b"a" * 70000
    + b"\r\nx\r\n0\r\n\r\n",
    b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nX: " + b"a" * 70000
    + b"\r\n\r\n",
    b"HTTP/1.1 200 OK\r\nX: " + b"a" * 70000 + b"\r\nContent-Length: 0\r\n\r\n",
    b"HTTP/1.1 200 OK\r\n" + b"X: 1\r\n" * 300 + b"Content-Length: 0\r\n\r\n",
    b"HTTP/1.1 100 Continue\r\n\r\n" * 20 + answer(),
    b"HTTP/1.1 200 OK\r\nX: 1",
]


def broken(run, check):
    def script(method, path, head, body):
        return (BROKEN[int(path[1:])],)

    with Peer(script) as peer:
        for i, data in enumerate(BROKEN):
            out = run("GET", "%s/%d" % (peer.url, i))
            check("broken response %d %r" % (i, data[:60]), True,
                  out.startswith("error: httpFetch"))
    check("nobody listens", True, run("GET", "http://127.0.0.1:1/").startswith("error: "))


def redirects(run, check):
    def other(method, path, head, body):
        return answer(head + b"\n" + body)

    with Peer(other) as far:
        def script(method, path, head, body):
            if path.startswith(b"/to/"):
                code, _, target = path[4:].partition(b"/")
                if target == b"far":
                    where = far.url.encode() + b"/there"
                else:
                    where = b"/" + target
                return answer(b"moved", code + b" X", b"Location: " + where + b"\r\n")
            if path == b"/loop":
                return answer(b"", b"302 X", b"Location: loop\r\n")
            if path == b"/https":
                return answer(b"", b"302 X", b"Location: https://127.0.0.1/\r\n")
            if path == b"/nowhere":
                return answer(b"stays", b"302 X")
            return answer(method + b" " + path + b" " + body)

        with Peer(script) as peer:
            url = peer.url
            for code, method, expected in ((301, "POST", "GET /end "), (302, "POST", "GET /end "),
                                           (303, "PUT", "GET /end "), (303, "POST", "GET /end "),
                                           (307, "POST", "POST /end data"),
                                           (308, "PUT", "PUT /end data"),
                                           (301, "PUT", "PUT /end data")):
                out = run(method, "%s/to/%d/end" % (url, code), "@body", "data")
                check("%d %s" % (code, method), "200  %d\n%s\n" % (len(expected), expected), out)
            check("301 GET: one connection", 1, (lambda before: (
                run("GET", url + "/to/301/end"), peer.connections - before)[1])(peer.connections))
            secrets = ("Authorization", "s1", "Cookie", "s2", "Proxy-Authorization", "s3",
                       "X-Kept", "k")
            out = run("GET", url + "/to/302/far", *secrets)
            check("other server: secrets stay", (False, True),
                  (any(s in out for s in ("s1", "s2", "s3")), "X-Kept: k" in out))
            run("GET", url + "/to/302/end", *secrets)
            check("same server: secrets go", True, b"Cookie: s2" in peer.requests[-1][0])
            check("loop", True, "more than 5 redirects" in run("GET", url + "/loop"))
            check("limit 1", True,
                  "more than 1 redirects" in run("GET", url + "/loop", "@redirects", 1))
            check("not followed", "302  0\n\n", run("GET", url + "/loop", "@redirects", 0))
            check("no Location", "302  5\nstays\n", run("GET", url + "/nowhere"))
            check("to https", True, "https is not supported" in run("GET", url + "/https"))


def connections(run, check):
    state = {"count": 0}

    def script(method, path, head, body):
        state["count"] += 1
        if path == b"/then-gone":
            return (answer(),)  # says keep-alive by omission, then closes
        if path == b"/say-close":
            return (answer(fields=b"Connection: close\r\n"),)
        if path == b"/extra":
            return answer() + b"junk"
        if path == b"/drop-next":
            def drop(connection):
                connection.sendall(answer())
                connection.recv(65536)  # the next request arrives, and dies unanswered
                connection.close()
            return (drop,)
        return answer()

    one = "200  2\nok\n"
    for name, paths, expected in (
            ("kept", ("/", "/", "/"), 1), ("closed by the server", ("/then-gone", "/"), 2),
            ("says close", ("/say-close", "/"), 2), ("stray bytes", ("/extra", "/"), 2),
            ("retried", ("/drop-next", "/"), 2)):
        with Peer(script) as peer:
            arguments = []
            for path in paths:
                arguments += ["GET", peer.url + path]
            check(name, one * len(paths), run("several", *arguments))
            check(name + ": connections", expected, peer.connections)
    with Peer(script) as peer:
        out = run("several", "GET", peer.url + "/then-gone", "POST", peer.url + "/")
        check("POST after a closed connection", (one * 2, 2), (out, peer.connections))
    with Peer(script) as peer:
        out = run("several", "GET", peer.url + "/drop-next", "POST", peer.url + "/")
        check("POST is not repeated", True, out.startswith(one + "error: "))
        check("POST is not repeated: connections", 1, peer.connections)
    with Peer(script) as peer:
        out = run("several", "GET", peer.url + "/", "GET", peer.url + "/",
                  environment={"SAQUT_HTTP_TEST_TIMES": "0,50"})
        check("idle connections expire", (one * 2, 2), (out, peer.connections))


def limits(run, work, check):
    big = os.urandom(1 << 20) * 40

    def script(method, path, head, body):
        if path == b"/big":
            return answer(big)
        if path == b"/large":
            return answer(b"x" * 1000)
        if path == b"/chunked-large":
            return (b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3e8\r\n" + b"x" * 1000
                    + b"\r\n0\r\n\r\n")
        if path == b"/slow":
            def drip(connection):
                try:
                    for byte in answer(b"y" * 100):
                        connection.sendall(bytes([byte]))
                        time.sleep(0.05)
                except OSError:
                    pass
            return (drip,)
        if path == b"/silent":
            return lambda connection: time.sleep(3)
        return answer()

    with Peer(script) as peer:
        url = peer.url
        target = work / "downloaded"
        out = run("download", url + "/big", target)
        check("download", True,
              out.startswith("200 %d\nerror: read" % len(big)) and "closed" in out)
        check("download: the bytes", True, target.read_bytes() == big)
        for path in ("/large", "/chunked-large"):
            check("maxBody " + path, True,
                  "larger than 999" in run("GET", url + path, "@max", 999))
            check("maxBody fits " + path, True,
                  run("GET", url + path, "@max", 1000).startswith("200  1000\n"))
        check("default maxBody", True, "larger than" in run("GET", url + "/big"))
        for path in ("/slow", "/silent"):
            start = time.monotonic()
            out = run("GET", url + path, "@timeout", 500)
            took = time.monotonic() - start
            check("timeout " + path, True, "timed out" in out)
            check("timeout %s after %.2f s" % (path, took), True, 0.4 < took < 2.5)
        check("timeout zero", True, run("GET", url, "@timeout", 0).startswith("error: "))
