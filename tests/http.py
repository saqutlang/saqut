#!/usr/bin/env python3
"""What of "http" needs a client of its own: raw bytes over 127.0.0.1 against a server written in
saQut, under `run` and ahead of time, with 1, 4 and 8 workers. Times are shortened through
SAQUT_HTTP_TEST_TIMES. Stops only processes started here.
usage: tests/http.py <saqut> [run|aot|<case name>...]
"""
import email.utils
import os
import random
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # run with `-I`
sys.dont_write_bytecode = True
import http_client
import http_files
import http_stream

SERVER = r"""
import { httpListen, fileResponse, textResponse, matchPath, HttpServer, HttpExchange,
         HttpRequest, HttpResponse, HttpHeader } from "http";
import { write } from "stderr";
import { sleep } from "thread";
import { args } from "sys";

HttpResponse show(request : HttpRequest) {
    let text : string = request.method + " " + request.path + " ?" + request.query;
    for (const header : HttpHeader in request.headers) {
        text = text + "\n" + header.name + "=" + header.value;
    }
    let body : byte[] = (text + "\n\n") as byte[];
    for (const b : byte in request.body) {
        body.push(b);
    }
    return {status = 200, headers = [], body = body};
}

void send(exchange : HttpExchange, response : HttpResponse) {
    exchange.reply(response) catch e {
        let other : HttpResponse = textResponse(500, e.message);
        exchange.reply(other) catch f {
            print(f.message);
        };
    };
}

void answer(folder : string, exchange : HttpExchange, server : HttpServer) {
    let request : HttpRequest = copy exchange.request;
    let path : string = request.path;
    let status : string[] = matchPath("/status/:code", path) ?? [];
    if (status.length == 1) {
        let code : int = int.parse(status[0]) catch e {
            yield 500;
        };
        send(exchange, textResponse(code, "body of " + status[0]));
    } else if (path == "/silent") {
        return;
    } else if (path == "/panic") {
        let none : int[] = [];
        print(none[1].toString());
    } else if (path == "/late-panic") {
        sleep(400);
        let none : int[] = [];
        print(none[1].toString());
    } else if (path == "/inject") {
        let response : HttpResponse = textResponse(200, "x");
        response.headers.push({name = "X-User", value = request.body as string});
        send(exchange, response);
    } else if (path == "/name") {
        let response : HttpResponse = textResponse(200, "x");
        response.headers.push({name = request.body as string, value = "1"});
        send(exchange, response);
    } else if (path == "/twice") {
        send(exchange, textResponse(200, "first"));
        exchange.reply(textResponse(200, "second")) catch e {
            print(e.message);
        };
    } else if (path == "/stop") {
        server.close();
        server.close();
        send(exchange, textResponse(200, "stopping"));
    } else if (path == "/slow") {
        sleep(700);
        send(exchange, textResponse(200, "slow"));
    } else if (path.startsWith("/show") || request.method == "POST") {
        send(exchange, show(request));
    } else {
        send(exchange, fileResponse(folder, request));
    }
}

int main() {
    let folder : string = args()[0];
    let server : HttpServer = httpListen("127.0.0.1", 0) catch e {
        print(e.message);
        return 1;
    };
    write(server.port.toString() + "\n") catch e {
    };
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return 1;
        } else {
            break;
        };
        spawn answer(folder, move exchange, copy server);
    }
    print("served");
    return 0;
}
"""

FAILURES = []
BINARY = random.Random(7).randbytes(3 << 20)


def check(name, expected, got):
    if expected != got:
        FAILURES.append("%s: expected %.300r, got %.300r" % (name, expected, got))


def make_site(work):
    site = work / "root" / "site"
    (site / "sub").mkdir(parents=True)
    (site / ".git").mkdir()
    (site / "index.html").write_bytes(b"<h1>home</h1>\n")
    (site / "sub" / "index.html").write_bytes(b"sub\n")
    (site / "s %20:\u00e9").mkdir()
    (site / "s %20:\u00e9" / "index.html").write_bytes(b"odd\n")
    (site / "empty").mkdir()
    (site / "a b.TXT").write_bytes(b"space\n")
    (site / "data.bin").write_bytes(BINARY)
    (site / ".env").write_bytes(b"SECRET\n")
    (site / ".git" / "config").write_bytes(b"SECRET\n")
    (work / "root" / "secret.txt").write_bytes(b"SECRET\n")
    (site / "link.txt").symlink_to(work / "root" / "secret.txt")
    return site


class Server:
    """One server process; `times` is SAQUT_HTTP_TEST_TIMES."""

    def __init__(self, command, site, times="", workers=None):
        # an ASan build keeps freed memory back, which `case_leaks` would take for growth
        environment = dict(os.environ, SAQUT_HTTP_TEST_TIMES=times,
                           ASAN_OPTIONS="quarantine_size_mb=1:thread_local_quarantine_size_kb=64")
        if workers:
            environment["SAQUT_WORKERS"] = str(workers)
        self.process = subprocess.Popen(command + [str(site)], env=environment,
                                        stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        ready, _, _ = select.select([self.process.stderr], [], [], 60)
        line = self.process.stderr.readline() if ready else b""
        if not line.strip().isdigit():
            self.process.kill()
            raise RuntimeError("the server did not start: %r" % (line + self.process.stderr.read()))
        self.port = int(line)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait()

    def connect(self, timeout=20):
        return socket.create_connection(("127.0.0.1", self.port), timeout=timeout)

    def stop(self, name):
        """`/stop` ends the program; its output. Nothing may keep it running."""
        reply = fetch(self, get("/stop"))
        check(name + ": stop", (200, b"stopping"), (reply.status, reply.body))
        try:
            out, err = self.process.communicate(timeout=20)
        except subprocess.TimeoutExpired:
            FAILURES.append(name + ": the program did not end after close()")
            return "", ""
        check(name + ": exit", 0, self.process.returncode)
        return out.decode(), err.decode()


class Reply:
    def __init__(self, status=0, headers=None, body=b""):
        self.status, self.headers, self.body = status, headers or {}, body


class Reader:
    """Responses from a connection, one by one."""

    def __init__(self, connection):
        self.connection, self.buffer, self.reset = connection, b"", False

    def more(self):
        try:
            part = self.connection.recv(65536)
        except socket.timeout:
            raise
        except OSError:
            self.reset = True
            return False
        self.buffer += part
        return bool(part)

    def reply(self, head=False):
        while b"\r\n\r\n" not in self.buffer:
            if not self.more():
                return Reply()
        top, self.buffer = self.buffer.split(b"\r\n\r\n", 1)
        lines = top.decode("latin-1").split("\r\n")
        headers = {}
        for line in lines[1:]:
            name, _, value = line.partition(": ")
            headers[name.lower()] = value
        # anything left over from an earlier answer (a body nobody announced) shows here
        status = int(lines[0].split()[1]) if lines[0].startswith("HTTP/1.1 ") else -1
        length = 0 if head or status in (100, 204, 304) else int(headers.get("content-length", 0))
        while len(self.buffer) < length:
            if not self.more():
                break
        body, self.buffer = self.buffer[:length], self.buffer[length:]
        return Reply(status, headers, body)

    def ended(self):
        """The server closed cleanly and said nothing more."""
        while self.more():
            pass
        return not self.buffer and not self.reset


def get(target, more="", method="GET", version="1.1"):
    return ("%s %s HTTP/%s\r\nHost: t\r\n%s\r\n" % (method, target, version, more)).encode()


def post(target, body, more=""):
    return get(target, "Content-Length: %d\r\n%s" % (len(body), more), "POST") + body


def fetch(server, data, head=False):
    with server.connect() as connection:
        connection.sendall(data)
        return Reader(connection).reply(head)


# ---- cases against a server with the normal times


def case_keep_alive(server, _):
    with server.connect() as connection:
        reader = Reader(connection)
        for i in range(20):
            connection.sendall(get("/show/%d" % i))
            check("keep-alive %d" % i, b"GET /show/%d ?\nhost=t\n\n" % i, reader.reply().body)
        connection.sendall(get("/show", "Connection: close\r\n"))
        check("keep-alive: close is said", "close", reader.reply().headers.get("connection"))
        check("keep-alive: then closed", True, reader.ended())
    with server.connect() as connection:
        reader = Reader(connection)
        connection.sendall(get("/show", version="1.0") + get("/show/never"))
        check("1.0", (200, "close"), (lambda r: (r.status, r.headers.get("connection")))(
            reader.reply()))
        check("1.0: closed, the rest unread", True, reader.ended())


def case_pipelining(server, _):
    requests = b"".join([get("/slow"), post("/show/2", b"two"),
                         get("/show/3", "Transfer-Encoding: chunked\r\n", "POST")
                         + b"5\r\nthree\r\n0\r\nX: y\r\n\r\n",
                         get("/index.html"), get("/show/5", "Connection: close\r\n"),
                         get("/show/6")])
    for step in (len(requests), 7):
        with server.connect() as connection:
            for at in range(0, len(requests), step):
                connection.sendall(requests[at:at + step])
            reader = Reader(connection)
            check("pipelining 1", b"slow", reader.reply().body)
            check("pipelining 2", True, reader.reply().body.endswith(b"\n\ntwo"))
            check("pipelining 3", True, reader.reply().body.endswith(b"\n\nthree"))
            check("pipelining 4", b"<h1>home</h1>\n", reader.reply().body)
            check("pipelining 5", True, reader.reply().body.startswith(b"GET /show/5"))
            check("pipelining: nothing after close", True, reader.ended())


SMUGGLING = [
    (b"Content-Length: 4\r\nTransfer-Encoding: chunked\r\n", b"0\r\n\r\n", 400),
    (b"Transfer-Encoding: chunked\r\nContent-Length: 4\r\n", b"0\r\n\r\n", 400),
    (b"Content-Length: 0\r\nContent-Length: 4\r\n", b"", 400),
    (b"Content-Length: 4, 4\r\n", b"abcd", 400),
    (b"Content-Length: +4\r\n", b"abcd", 400),
    (b"Content-Length : 4\r\n", b"abcd", 400),
    (b"Content-Length: 18446744073709551620\r\n", b"", 400),
    (b"Transfer-Encoding: gzip, chunked\r\n", b"0\r\n\r\n", 501),
    (b"Transfer-Encoding: chunked\r\nTransfer-Encoding: identity\r\n", b"0\r\n\r\n", 400),
    (b"Transfer-Encoding: xchunked\r\n", b"0\r\n\r\n", 501),
    (b"Transfer-Encoding:\x0bchunked\r\n", b"0\r\n\r\n", 400),
    (b" Transfer-Encoding: chunked\r\n", b"0\r\n\r\n", 400),
    (b"X: y\r\n Transfer-Encoding: chunked\r\n", b"0\r\n\r\n", 400),
    (b"X: y\nTransfer-Encoding: chunked\r\n", b"0\r\n\r\n", 400),
    (b"X: y\rTransfer-Encoding: chunked\r\n", b"0\r\n\r\n", 400),
    (b"Transfer-Encoding: chunked\r\n", b"3\nabc\r\n0\r\n\r\n", 400),
    (b"Transfer-Encoding: chunked\r\n", b"0x3\r\nabc\r\n0\r\n\r\n", 400),
    (b"Transfer-Encoding: chunked\r\n", b"2\r\nabc\r\n0\r\n\r\n", 400),
    (b"Host: u\r\n", b"", 400),
]


def case_smuggling(server, _):
    marker = get("/show/smuggled")
    for fields, body, status in SMUGGLING:
        name = "smuggling %r %r" % (fields, body)
        with server.connect() as connection:
            reader = Reader(connection)
            connection.sendall(b"POST /show HTTP/1.1\r\nHost: t\r\n" + fields + b"\r\n" + body
                               + marker)
            reply = reader.reply()
            check(name, (status, "close"), (reply.status, reply.headers.get("connection")))
            # the answer arrives whole, the bytes behind the bad request are never served
            check(name + ": one answer, then the end", True, reader.ended())


def case_refusals_with_unread_data(server, _):
    # without the two-step close the unread bytes turn the answer into a reset
    for _ in range(5):
        with server.connect() as connection:
            connection.sendall(b"BAD\r\n\r\n" + b"x" * 200000)
            time.sleep(0.05)
            reader = Reader(connection)
            check("refusal with unread data", 400, reader.reply().status)
            check("refusal with unread data: clean end", True, reader.ended())
    with server.connect() as connection:
        connection.sendall(get("/show", "Connection: close\r\n") + b"y" * 200000)
        time.sleep(0.05)
        reader = Reader(connection)
        check("close with unread data", 200, reader.reply().status)
        check("close with unread data: clean end", True, reader.ended())


def case_bodies(server, _):
    limit = 1 << 20
    for size, status in ((limit - 1, 200), (limit, 200), (limit + 1, 413)):
        body = BINARY[:size]
        reply = fetch(server, post("/show", body))
        check("length %d" % size, status, reply.status)
        if status == 200:
            check("length %d: the bytes" % size, True, reply.body.endswith(b"\n\n" + body))
        chunked = b"".join(b"%x\r\n%s\r\n" % (len(body[at:at + 60000]), body[at:at + 60000])
                           for at in range(0, size, 60000))
        reply = fetch(server, get("/show", "Transfer-Encoding: chunked\r\n", "POST") + chunked
                      + b"0\r\n\r\n")
        check("chunked %d" % size, status, reply.status)
    check("header section", 431, fetch(server, get("/", "A: " + "a" * 66000 + "\r\n")).status)
    check("request line", 414, fetch(server, get("/" + "a" * 9000)).status)


def case_continue(server, _):
    with server.connect() as connection:
        reader = Reader(connection)
        connection.sendall(get("/show", "Content-Length: 4\r\nExpect: 100-continue\r\n", "POST"))
        check("continue", 100, reader.reply().status)
        connection.sendall(b"body")
        check("continue: then the answer", True, reader.reply().body.endswith(b"\n\nbody"))
    reply = fetch(server, get("/show", "Content-Length: 4\r\nExpect: 100-continue\r\n", "POST")
                  + b"body")
    check("continue: not after the body came", 200, reply.status)


def case_methods_and_statuses(server, _):
    with server.connect() as connection:
        reader = Reader(connection)
        connection.sendall(get("/data.bin", method="HEAD") + get("/status/204")
                           + get("/status/304") + get("/show/end"))
        reply = reader.reply(head=True)
        check("HEAD", (200, str(len(BINARY))), (reply.status, reply.headers.get("content-length")))
        for status in (204, 304):
            reply = reader.reply()
            check(str(status), (status, None),
                  (reply.status, reply.headers.get("content-length")))
        check("nothing of a body between", True, reader.reply().body.startswith(b"GET /show/end"))
    check("status 999", 500, fetch(server, get("/status/999")).status)
    check("status 100", 500, fetch(server, get("/status/100")).status)
    check("status 599", 599, fetch(server, get("/status/599")).status)


def case_response_headers(server, _):
    for value in (b"a\r\nSet-Cookie: x", b"a\nb", b"a\rb", b"a\x00b"):
        reply = fetch(server, post("/inject", value))
        check("inject %r" % value, (500, None), (reply.status, reply.headers.get("set-cookie")))
    check("tab and high bytes pass", "a\tb\xc3\xa9",
          fetch(server, post("/inject", b"a\tb\xc3\xa9")).headers.get("x-user"))
    for name in (b"Content-Length", b"CONNECTION", b"transfer-encoding", b"a b", b"a:b",
                 b"a\r\nb", b""):
        check("header name %r" % name, 500, fetch(server, post("/name", name)).status)
    check("header name", "1", fetch(server, post("/name", b"X-Ok")).headers.get("x-ok"))
    check("a Date of the handler stays the only one", "1",
          fetch(server, post("/name", b"Date")).headers.get("date"))


def case_files(server, site):
    def served(target):
        reply = fetch(server, get(target))
        return reply.status, reply.headers.get("content-type"), reply.body

    check("index", (200, "text/html; charset=utf-8", b"<h1>home</h1>\n"), served("/"))
    for target, place in (("/sub", "./sub/"), ("/sub?a=1&b", "./sub/?a=1&b"), ("//sub", "./sub/"),
                          ("/s%20%2520:%C3%A9", "./s%20%2520%3A%C3%A9/")):
        reply = fetch(server, get(target))
        check("directory without its slash " + target, (301, place),
              (reply.status, reply.headers.get("location")))
    check("directory without a page", 404, served("/empty")[0])
    date = fetch(server, get("/")).headers.get("date", "")
    age = time.time() - email.utils.parsedate_to_datetime(date).timestamp() if date else None
    check("date", True, age is not None and -5 < age < 60 and date.endswith(" GMT"))
    check("directory/", (200, "text/html; charset=utf-8", b"sub\n"), served("/sub/"))
    check("encoded space, upper case type", (200, "text/plain; charset=utf-8", b"space\n"),
          served("/a%20b.TXT"))
    check("binary", (200, "application/octet-stream", BINARY), served("/data.bin"))
    for target in ("/.env", "/.git/config", "/%2eenv", "/.", "/missing", "/sub/index.html/",
                   "/index.html/x", "//.env"):
        check("hidden or missing " + target, 404, served(target)[0])
    for target in ("/..%2fsecret.txt", "/%2e%2e/secret.txt", "/sub/%2E%2E%2F%2E%2E/secret.txt",
                   "/../secret.txt"):
        check("escape " + target, 400, served(target)[0])
    check("double encoding", 404, served("/%252e%252e%252fsecret.txt")[0])
    # documented: symbolic links below the root are followed, also out of it
    check("symbolic link", (200, b"SECRET\n"), (served("/link.txt")[0], served("/link.txt")[2]))
    reply = fetch(server, get("/index.html", method="DELETE"))
    check("405", (405, "GET, HEAD"), (reply.status, reply.headers.get("allow")))


def case_half_close(server, _):
    with server.connect() as connection:
        connection.sendall(get("/slow"))
        connection.shutdown(socket.SHUT_WR)
        reader = Reader(connection)
        check("half close", b"slow", reader.reply().body)
        check("half close: end", True, reader.ended())
    with server.connect() as connection:
        connection.sendall(b"GET / HTTP/1.1\r\nHo")
        connection.shutdown(socket.SHUT_WR)
        check("half request", True, Reader(connection).ended())


def reset(connection):
    connection.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
    connection.close()


def case_resets(server, _):
    for i in range(60):
        connection = server.connect()
        data = (b"", b"GET / HT", get("/")[:-2], post("/show", b"x" * 100)[:-50],
                get("/data.bin"), get("/slow"))[i % 6]
        connection.sendall(data)
        if i % 4 == 0:
            time.sleep(0.01)
        reset(connection)
    check("after resets", 200, fetch(server, get("/")).status)


def case_many(server, _):
    def one(i):
        with server.connect(60) as connection:
            reader = Reader(connection)
            for k in range(3):
                connection.sendall(get("/show/%d/%d" % (i, k)))
                if not reader.reply().body.startswith(b"GET /show/%d/%d " % (i, k)):
                    return False
        return True

    with ThreadPoolExecutor(64) as pool:
        check("many connections", 300, sum(pool.map(one, range(300))))


def case_leaks(server, _):
    def descriptors():
        return len(os.listdir("/proc/%d/fd" % server.process.pid))

    def resident():
        for line in Path("/proc/%d/status" % server.process.pid).read_text().splitlines():
            if line.startswith("VmRSS:"):
                return int(line.split()[1])
        return 0

    def rounds(count):
        for i in range(count):
            fetch(server, (get("/", "Connection: close\r\n"), b"BAD\r\n\r\n",
                           post("/show", BINARY[:50000], "Connection: close\r\n"),
                           get("/twice", "Connection: close\r\n"))[i % 4])
            if i % 5 == 0:
                server.connect().close()

    rounds(200)
    time.sleep(0.5)
    before, memory = descriptors(), resident()
    rounds(1000)
    time.sleep(1.5)
    check("descriptors after 1000 requests", True, descriptors() <= before)
    grown = resident() - memory
    check("memory after 1000 requests (grew %d KiB)" % grown, True, grown < 30000)


NORMAL = [case_keep_alive, case_pipelining, case_smuggling, case_refusals_with_unread_data,
          case_bodies, case_continue, case_methods_and_statuses, case_response_headers,
          case_files, case_half_close, case_resets, case_many]


# ---- cases with a server of their own


def times_of_requests(command, site):
    # request 1.5 s, idle 3 s, reply 1 s, linger 0.3 s
    with Server(command, site, "1500,3000,1000,300") as server:
        def slow_bytes():
            with server.connect() as connection:
                start = time.monotonic()
                for byte in get("/show"):
                    try:
                        connection.sendall(bytes([byte]))
                    except OSError:
                        break
                    if select.select([connection], [], [], 0.25)[0]:
                        break
                reply = Reader(connection).reply()
                took = time.monotonic() - start
                check("one byte at a time: 408", 408, reply.status)
                check("one byte at a time: after the time of a request (%.2f s)" % took, True,
                      1.3 < took < 2.8)

        def silent_new():
            with server.connect() as connection:
                start = time.monotonic()
                check("silent connection: closed without a word", True, Reader(connection).ended())
                took = time.monotonic() - start
                check("silent new connection (%.2f s)" % took, True, 1.3 < took < 2.8)

        def idle():
            with server.connect() as connection:
                reader = Reader(connection)
                connection.sendall(get("/show/1"))
                reader.reply()
                time.sleep(2.2)  # longer than a request, shorter than idle
                connection.sendall(get("/show/2"))
                check("idle below the limit", 200, reader.reply().status)
                time.sleep(2.0)
                # the time of the request starts with its first byte
                connection.sendall(get("/show/3")[:10])
                time.sleep(1.0)
                connection.sendall(get("/show/3")[10:])
                check("request time from the first byte", 200, reader.reply().status)
                start = time.monotonic()
                check("idle: closed without a word", True, reader.ended())
                took = time.monotonic() - start
                check("idle time (%.2f s)" % took, True, 2.7 < took < 4.5)

        def body_too_slow():
            with server.connect() as connection:
                connection.sendall(get("/show", "Content-Length: 100\r\n", "POST") + b"x")
                check("unfinished body", 408, Reader(connection).reply().status)

        def no_reply(target):
            with server.connect() as connection:
                start = time.monotonic()
                connection.sendall(get(target))
                check(target + ": closed", True, Reader(connection).ended())
                took = time.monotonic() - start
                check(target + ": after the reply time (%.2f s)" % took, True, 0.8 < took < 2.5)

        def panicked():
            with server.connect() as connection:
                start = time.monotonic()
                connection.sendall(get("/panic"))
                dead_handler("/panic", Reader(connection), start)

        with ThreadPoolExecutor(8) as pool:
            jobs = [pool.submit(f) for f in (slow_bytes, silent_new, idle, body_too_slow)]
            jobs += [pool.submit(no_reply, "/silent"), pool.submit(panicked)]
            for job in jobs:
                job.result()
        check("after panic: serving", 200, fetch(server, get("/")).status)
        out, err = server.stop("times")
        check("times: output", "served\n", out)
        check("times: the panic was reported", True, "array index out of bounds" in err)


def connection_limit(command, site):
    with Server(command, site, "8000,8000,8000,300,3") as server:
        held = [server.connect() for _ in range(3)]
        time.sleep(0.3)
        with server.connect() as fourth:
            fourth.sendall(get("/show"))
            check("limit: the fourth waits", [], select.select([fourth], [], [], 0.7)[0])
            held.pop().close()
            fourth.settimeout(5)
            check("limit: served when one goes", 200, Reader(fourth).reply().status)
        for connection in held:
            connection.close()
        # connections of dead handlers free their places at once
    with Server(command, site, "8000,8000,8000,300,2") as server:
        stuck = [server.connect() for _ in range(2)]
        for connection in stuck:
            connection.sendall(get("/panic"))
        start = time.monotonic()
        check("limit after panics: served", 200, fetch(server, get("/show")).status)
        check("limit after panics: before the reply time", True, time.monotonic() - start < 4)
        server.stop("limit after panics")
        for connection in stuck:
            connection.close()


def close_while_busy(command, site):
    with Server(command, site) as server:
        idle = server.connect()
        half = server.connect()
        half.sendall(b"GET / HT")
        busy = server.connect()
        busy.sendall(get("/slow"))
        time.sleep(0.2)
        start = time.monotonic()
        out, _ = server.stop("close while busy")
        check("close while busy: output", "served\n", out)
        check("close while busy: soon", True, time.monotonic() - start < 8)
        reader = Reader(busy)
        reply = reader.reply()
        check("close while busy: the accepted request is answered", (b"slow", "close"),
              (reply.body, reply.headers.get("connection")))
        check("close while busy: idle closed", True, Reader(idle).ended())
        check("close while busy: unfinished closed", True, Reader(half).ended())
        for connection in (idle, half, busy):
            connection.close()


def panic_then_close(command, site):
    # close() must not wait for the connection of a dead handler
    with Server(command, site) as server:
        connection = server.connect()
        connection.sendall(get("/panic"))
        time.sleep(0.3)
        start = time.monotonic()
        server.stop("panic then close")
        check("panic then close: at once", True, time.monotonic() - start < 8)
        connection.close()


def dead_handler(name, reader, start):
    """The answer to a request whose handler died: a 500 that says nothing, then the close."""
    reply = reader.reply()
    check(name + ": 500", (500, "close", b"Internal Server Error\n"),
          (reply.status, reply.headers.get("connection"), reply.body))
    check(name + ": closed", True, reader.ended())
    took = time.monotonic() - start
    check(name + ": long before the reply time (%.2f s)" % took, True, took < 4)


def dead_handlers(command, site):
    # the reply time is 8 s: whatever ends sooner was not ended by it
    with Server(command, site, "8000,8000,8000,300") as server:
        with server.connect() as connection:
            reader = Reader(connection)
            connection.sendall(get("/show/1"))
            check("kept: first", 200, reader.reply().status)
            start = time.monotonic()
            connection.sendall(get("/panic"))
            dead_handler("panic on a kept connection", reader, start)
        with server.connect() as connection:
            start = time.monotonic()
            connection.sendall(get("/panic", method="HEAD"))
            reader = Reader(connection)
            reply = reader.reply(head=True)
            check("HEAD panic: 500", (500, "close"),
                  (reply.status, reply.headers.get("connection")))
            check("HEAD panic: no body", True, reader.ended())
            check("HEAD panic: soon", True, time.monotonic() - start < 4)
        with server.connect() as connection:
            # a client that is gone before the handler dies
            connection.sendall(get("/late-panic"))
        with server.connect() as connection:
            # one that resets the connection
            connection.sendall(get("/late-panic"))
            time.sleep(0.1)
            connection.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        time.sleep(1.0)
        start = time.monotonic()
        check("panics with no client: serving", 200, fetch(server, get("/show")).status)
        out, err = server.stop("dead handlers")
        check("dead handlers: all four died", 4, err.count("array index out of bounds"))
        check("dead handlers: nothing left to wait for", True, time.monotonic() - start < 4)


def second_reply(command, site):
    with Server(command, site) as server:
        check("twice: one answer", b"first", fetch(server, get("/twice")).body)
        out, _ = server.stop("twice")
        check("twice: the second reply is an error", True, "reply: the exchange is over" in out)


def late_reply(command, site):
    with Server(command, site, "8000,8000,200,300") as server:
        with server.connect() as connection:
            connection.sendall(get("/slow"))
            check("late reply: closed", True, Reader(connection).ended())
        out, _ = server.stop("late reply")
        check("late reply: an error for the handler", True, "reply: the exchange is over" in out)


def serve_all(command, site, label, workers=None):
    """The cases that share one server."""
    with Server(command, site, workers=workers) as server:
        with ThreadPoolExecutor(6) as pool:
            jobs = {case: pool.submit(case, server, site) for case in NORMAL}
            for case, job in jobs.items():
                try:
                    job.result()
                except (OSError, ValueError, IndexError) as error:
                    FAILURES.append("%s %s: %r" % (label, case.__name__, error))
        case_leaks(server, site)
        check(label + ": the server is alive", None, server.process.poll())
        out, err = server.stop(label)
        check(label + ": output", "served\n", out.replace(
            "reply: the exchange is over: answered already, or its time ran out\n", ""))
        check(label + ": stderr", "", "".join(
            line for line in err.splitlines(True) if "reply:" not in line))


ALONE = [times_of_requests, connection_limit, close_while_busy, panic_then_close, second_reply,
         late_reply, dead_handlers]


def guarded(name, function, *arguments):
    try:
        function(*arguments)
    except (OSError, ValueError, IndexError, RuntimeError) as error:
        FAILURES.append("%s: %r" % (name, error))


def main():
    saqut = os.path.abspath(sys.argv[1])
    wanted = sys.argv[2:]
    work = Path(tempfile.mkdtemp(prefix="saqut-http-"))
    try:
        site = make_site(work)
        source = work / "server.sqt"
        source.write_text(SERVER)
        run = [saqut, "run", str(source), "--"]
        binary = work / "server"
        built = subprocess.run([saqut, "build", str(source), "-o", str(binary)],
                               capture_output=True, timeout=300)
        check("build", 0, built.returncode)
        aot = [str(binary)]
        client = work / "client.sqt"
        client.write_text(http_client.CLIENT)
        fetcher = work / "client"
        built = subprocess.run([saqut, "build", str(client), "-o", str(fetcher)],
                               capture_output=True, timeout=300)
        # a program that fetches may be given an https:// address: `build` says what that needs
        optional = (b"optional at run time: libssl.so.3 or libssl.so.4, with the libcrypto of "
                    b"the same OpenSSL (only for HTTPS)\n")
        check("build of the client", (0, optional), (built.returncode, built.stderr))
        stream = work / "stream.sqt"
        stream.write_text(http_stream.SERVER)
        streamer = work / "stream"
        built = subprocess.run([saqut, "build", str(stream), "-o", str(streamer)],
                               capture_output=True, timeout=300)
        # `streamBodies` goes with the options that can also carry a certificate
        check("build of the streaming server", (0, optional), (built.returncode, built.stderr))
        files = work / "files.sqt"
        files.write_text(http_files.SERVER)
        giver = work / "giver"
        built = subprocess.run([saqut, "build", str(files), "-o", str(giver)],
                               capture_output=True, timeout=300)
        check("build of the file server", (0, b""), (built.returncode, built.stderr))
        with ThreadPoolExecutor(4) as pool:
            jobs = []
            if wanted:
                by_name = {f.__name__: f for f in ALONE}
                for name in wanted:
                    if name in by_name:
                        jobs.append(pool.submit(guarded, name, by_name[name], run, site))
                    elif name == "client":
                        jobs.append(pool.submit(guarded, name, http_client.run_clients,
                                                [saqut, "run", "-O0", str(client), "--"],
                                                work, check))
                    elif name == "stream":
                        jobs.append(pool.submit(guarded, name, http_stream.run_stream,
                                                [saqut, "run", "-O0", str(stream), "--"],
                                                check))
                    elif name == "files":
                        jobs.append(pool.submit(guarded, name, http_files.run_files,
                                                [saqut, "run", str(files), "--"], work, check))
                    elif name == "shared":
                        jobs.append(pool.submit(guarded, name, serve_all, run, site, name))
            else:
                jobs += [pool.submit(guarded, f.__name__, f, run, site) for f in ALONE]
                jobs += [pool.submit(guarded, "run, %d workers" % n, serve_all, run, site,
                                     "run, %d workers" % n, n) for n in (1, 4, 8)]
                jobs.append(pool.submit(guarded, "aot", serve_all, aot, site, "aot"))
                jobs += [pool.submit(guarded, "aot " + f.__name__, f, aot, site)
                         for f in (times_of_requests, close_while_busy)]
                jobs.append(pool.submit(guarded, "client", http_client.run_clients,
                                        [str(fetcher)], work, check))
                jobs.append(pool.submit(guarded, "stream", http_stream.run_stream,
                                        [str(streamer)], check))
                jobs.append(pool.submit(guarded, "files", http_files.run_files, [str(giver)],
                                        work, check))
            for job in jobs:
                job.result()
    finally:
        shutil.rmtree(work, ignore_errors=True)
    for failure in FAILURES:
        print("  [FAIL] http: " + failure)
    print("http tests: %d failed" % len(FAILURES))
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
