"""Streaming in both directions, the server's options and what else needs a server of its own
program: chunked responses, declared lengths, slow and vanished clients, uploads read piece by
piece, `100 Continue`, unread bodies. Part of tests/http.py."""
import os
import select
import socket
import subprocess
import time
from pathlib import Path

SERVER = r"""
import { httpListen, textResponse, headerValue, HttpServer, HttpExchange, HttpServerOptions,
         HttpHeader, HttpBody } from "http";
import { write } from "stderr";
import { sleep } from "thread";
import { args } from "sys";

void say(text : string) {
    write(text + "\n") catch e {
    };
}

Result<void> send(body : HttpBody, text : string) {
    body.write(text as byte[])?;
    return;
}

Result<void> answer(exchange : HttpExchange, server : HttpServer) {
    let path : string = exchange.request.path;
    let none : HttpHeader[] = [];
    if (path == "/stream") {
        let body : HttpBody = exchange.start(200, none)?;
        send(body, "one ")?;
        send(body, "")?;
        send(body, "two")?;
        body.close()?;
        body.write("late" as byte[]) catch e {
            say(e.message);
        };
        exchange.reply(textResponse(200, "again")) catch e {
            say(e.message);
        };
    } else if (path == "/events") {
        let headers : HttpHeader[] = [{name = "Content-Type", value = "text/event-stream"}];
        let body : HttpBody = exchange.start(200, headers)?;
        for (let i : int = 0; i < 3; i += 1) {
            send(body, "data: " + i.toString() + "\n\n")?;
            sleep(150);
        }
        body.close()?;
    } else if (path == "/sized" || path == "/short" || path == "/long") {
        let headers : HttpHeader[] = [{name = "content-length", value = "6"}];
        let body : HttpBody = exchange.start(200, headers)?;
        send(body, "abc")?;
        if (path == "/sized") {
            send(body, "def")?;
        }
        if (path == "/long") {
            body.write("defg" as byte[]) catch e {
                say(e.message);
            };
            send(body, "def")?;
        }
        body.close()?;
    } else if (path == "/badlength") {
        let headers : HttpHeader[] = [{name = "Content-Length", value = "-1"}];
        let body : HttpBody = exchange.start(200, headers) catch e {
            exchange.reply(textResponse(500, e.message))?;
            return;
        };
        body.close()?;
    } else if (path == "/empty") {
        let body : HttpBody = exchange.start(204, none)?;
        body.write("x" as byte[]) catch e {
            say(e.message);
        };
        body.close()?;
    } else if (path == "/flood") {
        let body : HttpBody = exchange.start(200, none)?;
        let block : byte[] = [];
        for (let i : int = 0; i < 65536; i += 1) {
            block.push(120);
        }
        let sent : int = 0;
        while (sent < 1000) {
            body.write(block) catch e {
                say("flood stopped after " + (sent < 800).toString() + ": " + e.message);
                return;
            };
            sent += 1;
            if (sent == 300) {
                say("flood 300");
            }
        }
        body.close()?;
        say("flood done");
    } else if (path == "/mute") {
        let body : HttpBody = exchange.start(200, none)?;
        send(body, "a")?;
    } else if (path == "/count" || path == "/slowcount") {
        let total : long = 0;
        let sum : long = 0;
        while (true) {
            let part : byte[] = exchange.read(4096) catch e {
                say(e.message);
                exchange.reply(textResponse(413, e.message))?;
                return;
            };
            if (part.isEmpty()) {
                break;
            }
            total += part.length as long;
            for (const b : byte in part) {
                sum += b as long;
            }
            if (path == "/slowcount") {
                sleep(30);
            }
        }
        exchange.reply(textResponse(200, total.toString() + " " + sum.toString()))?;
    } else if (path == "/ignore") {
        exchange.reply(textResponse(200, "ignored " + exchange.request.body.length.toString()))?;
    } else if (path == "/first") {
        let part : byte[] = exchange.read(3)?;
        exchange.reply(textResponse(200, part as string))?;
    } else if (path == "/body") {
        exchange.reply(textResponse(200, exchange.request.body as string))?;
    } else if (path == "/stop") {
        server.close();
        exchange.reply(textResponse(200, "stopping"))?;
    } else {
        exchange.reply(textResponse(200, "path " + path))?;
    }
    return;
}

void handle(exchange : HttpExchange, server : HttpServer) {
    answer(exchange, server) catch e {
        say(e.message);
    };
}

int main() {
    let given : string[] = args();
    let options : HttpServerOptions = {};
    for (let i : int = 0; i + 1 < given.length; i += 2) {
        let number : int = int.parse(given[i + 1]) catch e {
            yield 0;
        };
        if (given[i] == "maxBody") {
            options.maxBody = number;
        } else if (given[i] == "maxHeaderBytes") {
            options.maxHeaderBytes = number;
        } else if (given[i] == "requestTimeout") {
            options.requestTimeout = number;
        } else if (given[i] == "idleTimeout") {
            options.idleTimeout = number;
        } else if (given[i] == "maxConnections") {
            options.maxConnections = number;
        } else if (given[i] == "streamBodies") {
            options.streamBodies = number != 0;
        }
    }
    let server : HttpServer = httpListen("127.0.0.1", 0, options) catch e {
        say(e.message);
        return 1;
    };
    say(server.port.toString());
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            return 1;
        } else {
            break;
        };
        spawn handle(move exchange, copy server);
    }
    return 0;
}
"""


class Server:
    def __init__(self, command, options=(), environment=None):
        self.process = subprocess.Popen(
            command + [str(o) for o in options], stderr=subprocess.PIPE, stdout=subprocess.PIPE,
            env=dict(os.environ, **(environment or {})), bufsize=0)
        self.log = b""
        line = self.line()
        if not line.isdigit():
            self.process.kill()
            raise RuntimeError("the server did not start: %r" % line)
        self.port = int(line)

    def line(self, timeout=60):
        """The next line of the server's error output; b"" when none comes."""
        end = time.monotonic() + timeout
        while b"\n" not in self.log:
            left = end - time.monotonic()
            if left <= 0 or not select.select([self.process.stderr], [], [], left)[0]:
                return b""
            part = os.read(self.process.stderr.fileno(), 4096)
            if not part:
                return b""
            self.log += part
        line, self.log = self.log.split(b"\n", 1)
        return line

    def __enter__(self):
        return self

    def __exit__(self, *_):
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait()

    def connect(self, timeout=30):
        return socket.create_connection(("127.0.0.1", self.port), timeout=timeout)


class Reader:
    def __init__(self, connection):
        self.connection, self.buffer = connection, bytearray()

    def more(self):
        try:
            part = self.connection.recv(1 << 18)
        except socket.timeout:
            raise
        except OSError:
            return False
        self.buffer += part
        return bool(part)

    def take(self, size, skip=0):
        part = bytes(self.buffer[:size])
        del self.buffer[:size + skip]  # cheap at the front of a bytearray
        return part

    def until(self, mark):
        while (at := self.buffer.find(mark)) < 0:
            if not self.more():
                return self.take(len(self.buffer))
        return self.take(at, len(mark))

    def exactly(self, size):
        while len(self.buffer) < size and self.more():
            pass
        return self.take(size)

    def head(self):
        lines = self.until(b"\r\n\r\n").decode("latin-1").split("\r\n")
        status = int(lines[0].split()[1]) if lines[0] else 0
        return status, dict(l.lower().split(": ", 1) for l in lines[1:])

    def reply(self):
        status, headers = self.head()
        if headers.get("transfer-encoding") == "chunked":
            body = bytearray()
            while True:
                size = int(self.until(b"\r\n") or b"-1", 16)
                if size < 0:
                    return status, headers, bytes(body) + b"<cut>"
                if size == 0:
                    self.until(b"\r\n")
                    return status, headers, bytes(body)
                body += self.exactly(size)
                self.until(b"\r\n")
        length = 0 if status in (100, 204, 304) else int(headers.get("content-length", 0))
        return status, headers, self.exactly(length)

    def rest(self):
        while self.more():
            pass
        return bytes(self.buffer)


def request(path, method="GET", fields=b"", version=b"1.1"):
    return b"%s %s HTTP/%s\r\nHost: t\r\n%s\r\n" % (method.encode(), path.encode(), version, fields)


def upload(path, body, fields=b""):
    return request(path, "POST", b"Content-Length: %d\r\n%s" % (len(body), fields)) + body


def responses(command, check):
    with Server(command) as server:
        with server.connect() as connection:
            reader = Reader(connection)
            connection.sendall(request("/stream") + request("/sized") + request("/empty")
                               + request("/stream", "HEAD") + request("/sized", "HEAD")
                               + request("/next"))
            status, headers, body = reader.reply()
            check("chunked", (200, "chunked", b"one two"),
                  (status, headers.get("transfer-encoding"), body))
            check("write after close", b"write: the body is closed, or its time ran out",
                  server.line(10))
            check("reply after start", True, b"the exchange is over" in server.line(10))
            status, headers, body = reader.reply()
            check("declared length", (200, "6", None, b"abcdef"),
                  (status, headers.get("content-length"), headers.get("transfer-encoding"), body))
            status, headers, body = reader.reply()
            check("204", (204, None, None),
                  (status, headers.get("transfer-encoding"), headers.get("content-length")))
            check("204 write", b"write: this status has no body", server.line(10))
            status, headers = reader.head()
            check("HEAD chunked", (200, "chunked"), (status, headers.get("transfer-encoding")))
            server.line(10), server.line(10)
            status, headers = reader.head()
            check("HEAD sized", (200, "6"), (status, headers.get("content-length")))
            check("nothing of a body after HEAD", b"path /next", reader.reply()[2])
        with server.connect() as connection:
            connection.sendall(request("/stream", version=b"1.0"))
            reader = Reader(connection)
            status, headers = reader.head()
            check("1.0: until the close", (200, None, "close", b"one two"),
                  (status, headers.get("transfer-encoding"), headers.get("connection"),
                   reader.rest()))
            server.line(10), server.line(10)
        with server.connect() as connection:
            connection.sendall(request("/short"))
            reader = Reader(connection)
            status, headers = reader.head()
            check("short body: cut", (200, b"abc"), (status, reader.rest()))
            check("short body: said", b"close: only 3 of the declared 6 bytes were written",
                  server.line(10))
        with server.connect() as connection:
            connection.sendall(request("/long") + request("/next"))
            reader = Reader(connection)
            check("too long: refused whole", b"abcdef", reader.reply()[2])
            check("too long: said", b"write: more than the declared Content-Length of 6",
                  server.line(10))
            check("too long: then in order", b"path /next", reader.reply()[2])
        with server.connect() as connection:
            connection.sendall(request("/badlength"))
            check("bad Content-Length", (500, b"start: bad Content-Length"),
                  (lambda r: (r[0], r[2]))(Reader(connection).reply()))
        with server.connect() as connection:
            connection.sendall(request("/events"))
            reader = Reader(connection)
            reader.head()
            start = time.monotonic()
            reader.until(b"data: 0\n\n")
            first = time.monotonic() - start
            reader.until(b"0\r\n\r\n")
            whole = time.monotonic() - start
            check("events arrive one by one (%.2f, %.2f)" % (first, whole), True,
                  first < 0.2 and whole > 0.35)
        with server.connect() as connection:
            connection.sendall(request("/flood"))
            check("a slow client holds the writer", b"", server.line(1.5))
            reader = Reader(connection)
            status, headers, body = reader.reply()
            check("flood", (200, 1000 * 65536), (status, len(body)))
            check("flood lines", (b"flood 300", b"flood done"), (server.line(20), server.line(20)))
        connection = server.connect()
        connection.sendall(request("/flood"))
        time.sleep(0.5)
        connection.close()
        line = server.line(20)
        check("the client goes: an error " + repr(line), True,
              line.startswith(b"flood stopped after true: write: "))
        with server.connect() as connection:
            connection.sendall(request("/next"))
            check("still serving", b"path /next", Reader(connection).reply()[2])


def uploads(command, check):
    with Server(command, ("streamBodies", 1, "maxBody", 5000000)) as server:
        data = os.urandom(3000000)
        expected = b"%d %d" % (len(data), sum(data))
        with server.connect() as connection:
            reader = Reader(connection)
            connection.sendall(upload("/count", data) + request("/next"))
            check("upload", expected, reader.reply()[2])
            check("after an upload", b"path /next", reader.reply()[2])
            chunked = b"".join(b"%x\r\n%s\r\n" % (len(data[i:i + 70000]), data[i:i + 70000])
                               for i in range(0, len(data), 70000)) + b"0\r\nX: y\r\n\r\n"
            connection.sendall(request("/count", "POST", b"Transfer-Encoding: chunked\r\n")
                               + chunked + request("/next"))
            check("chunked upload", expected, reader.reply()[2])
            check("after a chunked upload", b"path /next", reader.reply()[2])
            connection.sendall(request("/count", "POST") + request("/body", "POST"))
            check("no body", b"0 0", reader.reply()[2])
            check("no body, not streamed into request", b"", reader.reply()[2])
        with server.connect() as connection:
            reader = Reader(connection)
            connection.sendall(request("/count", "POST",
                                       b"Content-Length: 3\r\nExpect: 100-continue\r\n"))
            check("continue at the first read", 100, reader.head()[0])
            connection.sendall(b"abc")
            check("continue: then the answer", b"3 294", reader.reply()[2])
        with server.connect() as connection:
            reader = Reader(connection)
            connection.sendall(request("/ignore", "POST",
                                       b"Content-Length: 3\r\nExpect: 100-continue\r\n"))
            status, headers, body = reader.reply()
            check("continue never asked: closed", (200, "close", b"ignored 0"),
                  (status, headers.get("connection"), body))
            check("continue never asked: end", b"", reader.rest())
        for path, answer in (("/ignore", b"ignored 0"), ("/first", b"abc")):
            with server.connect() as connection:
                reader = Reader(connection)
                connection.sendall(upload(path, b"abcdefgh" + request("/smuggled"))
                                   + request("/next"))
                check("unread small " + path, answer, reader.reply()[2])
                check("unread is not a request " + path, b"path /next", reader.reply()[2])
            with server.connect() as connection:
                reader = Reader(connection)
                connection.sendall(upload(path, request("/smuggled") * 20000))
                check("unread large " + path, 200, reader.reply()[0])
                check("unread large: closed, nothing served " + path, b"", reader.rest())
        with server.connect() as connection:
            connection.sendall(request("/count", "POST", b"Content-Length: 5000001\r\n"))
            check("declared above the limit", 413, Reader(connection).reply()[0])
        with server.connect() as connection:
            block = b"10000\r\n" + b"a" * 65536 + b"\r\n"
            reader = Reader(connection)
            try:
                connection.sendall(request("/count", "POST", b"Transfer-Encoding: chunked\r\n")
                                   + block * 100)
            except OSError:
                pass
            check("chunked above the limit", b"read: the body is too large", server.line(20))
        for bad in (b"zz\r\n", b"3\nabc\r\n", b"2\r\nabc\r\n", b"1;" + b"a" * 70000):
            with server.connect() as connection:
                connection.sendall(request("/count", "POST", b"Transfer-Encoding: chunked\r\n")
                                   + bad)
                status, headers, _ = Reader(connection).reply()
                # 400 when it came with the head, else the handler's answer to the failed read
                check("bad chunk %r" % bad[:10], (True, "close"),
                      (status in (400, 413), headers.get("connection")))
                if status == 413:
                    server.line(10)
        with server.connect() as connection:
            connection.sendall(request("/count", "POST", b"Content-Length: 10\r\n") + b"abc")
            connection.shutdown(socket.SHUT_WR)
            check("client leaves mid body",
                  b"read: the client closed the connection before the body was complete",
                  server.line(10))


def options(command, check):
    with Server(command, ("maxBody", 10, "maxHeaderBytes", 200, "requestTimeout", 500,
                          "idleTimeout", 900, "maxConnections", 2)) as server:
        def status(data):
            with server.connect() as connection:
                connection.sendall(data)
                return Reader(connection).reply()[0]

        check("maxBody", (200, 413), (status(upload("/body", b"x" * 10)),
                                      status(upload("/body", b"x" * 11))))
        check("maxHeaderBytes", 431, status(request("/", fields=b"A: " + b"a" * 300 + b"\r\n")))
        with server.connect() as connection:
            start = time.monotonic()
            connection.sendall(b"GET / HT")
            check("requestTimeout", 408, Reader(connection).reply()[0])
            check("requestTimeout: when", True, 0.4 < time.monotonic() - start < 2)
        with server.connect() as connection:
            reader = Reader(connection)
            connection.sendall(request("/next"))
            reader.reply()
            start = time.monotonic()
            reader.rest()
            took = time.monotonic() - start
            check("idleTimeout (%.2f)" % took, True, 0.8 < took < 2.5)
        held = [server.connect(), server.connect()]
        time.sleep(0.1)
        with server.connect() as third:
            third.sendall(request("/next"))
            check("maxConnections", [], select.select([third], [], [], 0.25)[0])
            check("maxConnections: then", b"path /next", Reader(third).reply()[2])
        for connection in held:
            connection.close()
    for bad in (("maxBody", -5), ("maxHeaderBytes", 1), ("requestTimeout", 0),
                ("idleTimeout", -1), ("maxConnections", 0)):
        done = subprocess.run(command + [str(b) for b in bad], capture_output=True, timeout=60)
        check("refused option %r" % (bad,), True,
              done.returncode == 1 and bad[0].encode() in done.stderr)
    # a writer that stays silent loses its connection after the reply time
    with Server(command, environment={"SAQUT_HTTP_TEST_TIMES": "0,0,500,200"}) as server:
        with server.connect() as connection:
            connection.sendall(request("/mute"))
            start = time.monotonic()
            reader = Reader(connection)
            check("silent writer", (200, b"1\r\na\r\n"),
                  (reader.head()[0], reader.rest()))
            check("silent writer: when", True, 0.3 < time.monotonic() - start < 2)


def run_stream(command, check):
    responses(command, check)
    uploads(command, check)
    options(command, check)
