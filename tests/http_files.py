"""`replyFile` (ranges, validators), query, form, cookie and multipart helpers and `upgrade`,
against a server written in saQut. Part of tests/http.py."""
import os
import time

from http_stream import Reader, Server, request, upload

SERVER = r"""
import { httpListen, textResponse, headerValue, cookies, setCookie, parseMultipart, mimeType,
         HttpServer, HttpExchange, HttpHeader, HttpResponse, CookieOptions, FormPart } from "http";
import { QueryPair } from "url";
import { Connection } from "net";
import { write } from "stderr";
import { args } from "sys";

void say(text : string) {
    write(text + "\n") catch e {
    };
}

string shown(pairs : QueryPair[]) {
    let out : string = "";
    for (const pair : QueryPair in pairs) {
        out = out + "[" + pair.name + "=" + pair.value + "]";
    }
    return out;
}

void echo(connection : Connection) {
    while (true) {
        let part : byte[] = connection.read(4096) catch e {
            break;
        };
        if (part.isEmpty()) {
            break;
        }
        connection.write(part) catch e {
            break;
        };
    }
    connection.close();
}

Result<void> answer(exchange : HttpExchange, folder : string) {
    let path : string = exchange.request.path;
    let text : string = "";
    if (path.startsWith("/file/")) {
        exchange.replyFile(folder + "/" + path.slice(6, path.length)) catch e {
            exchange.reply(textResponse(404, e.message))?;
        };
        return;
    } else if (path == "/query") {
        text = shown(exchange.request.queryPairs());
    } else if (path == "/form") {
        text = shown(exchange.request.formPairs()?);
    } else if (path == "/cookies") {
        text = shown(cookies(exchange.request));
    } else if (path == "/set") {
        let values : QueryPair[] = exchange.request.queryPairs();
        let options : CookieOptions = {path = "/", maxAge = 60, httpOnly = true, secure = true,
                                       sameSite = "Lax"};
        let response : HttpResponse = textResponse(200, "set");
        response.headers.push(setCookie(values[0].name, values[0].value, options)?);
        exchange.reply(response)?;
        return;
    } else if (path == "/parts") {
        let parts : FormPart[] = parseMultipart(exchange.request)?;
        for (const part : FormPart in parts) {
            text = text + "[" + part.name + "|" + (part.fileName ?? "-") + "|"
                + (part.contentType ?? "-") + "|" + part.data.length.toString() + "]";
        }
    } else if (path == "/who") {
        text = exchange.address + " " + mimeType("a/b.JPG") + " " + mimeType("x");
    } else if (path == "/ws") {
        let headers : HttpHeader[] = [{name = "Upgrade", value = "echo"}];
        let connection : Connection = exchange.upgrade(headers)?;
        spawn echo(connection);
        return;
    }
    exchange.reply(textResponse(200, text))?;
    return;
}

void handle(exchange : HttpExchange, folder : string) {
    answer(exchange, folder) catch e {
        say(e.message);
        exchange.reply(textResponse(400, e.message)) catch f {
        };
    };
}

int main() {
    let server : HttpServer = httpListen("127.0.0.1", 0) catch e {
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
        spawn handle(move exchange, args()[0]);
    }
    return 0;
}
"""


def ask(server, data):
    with server.connect() as connection:
        connection.sendall(data)
        return Reader(connection).reply()


def files(server, folder, data, check):
    def get(path, fields=b"", method="GET"):
        with server.connect() as connection:
            connection.sendall(request(path, method, fields + b"Connection: close\r\n"))
            reader = Reader(connection)
            status, headers = reader.head()
            return status, headers, reader.rest()

    size = len(data)
    status, headers, body = get("/file/data.bin")
    check("whole file", (200, str(size), "bytes", True),
          (status, headers.get("content-length"), headers.get("accept-ranges"), body == data))
    date = time.strftime("%a, %d %b %Y %H:%M:%S GMT",
                         time.gmtime(os.path.getmtime(folder / "data.bin")))
    check("date", date.lower(), headers.get("last-modified"))
    etag = headers["etag"].encode()
    status, headers, body = get("/file/data.bin", method="HEAD")
    check("HEAD", (200, str(size), b""), (status, headers.get("content-length"), body))
    for spec, first, last in (("0-0", 0, 0), ("5-9", 5, 9), ("100-", 100, size - 1),
                              ("-10", size - 10, size - 1), ("0-99999999", 0, size - 1),
                              ("-99999999", 0, size - 1),
                              ("%d-" % (size - 1), size - 1, size - 1)):
        status, headers, body = get("/file/data.bin", b"Range: bytes=%s\r\n" % spec.encode())
        check("range " + spec, (206, "bytes %d-%d/%d" % (first, last, size), True),
              (status, headers.get("content-range"), body == data[first:last + 1]))
    for spec in ("%d-" % size, "-0", "99999999-"):
        status, headers, _ = get("/file/data.bin", b"Range: bytes=%s\r\n" % spec.encode())
        check("unsatisfiable " + spec, (416, "bytes */%d" % size),
              (status, headers.get("content-range")))
    for spec in ("bytes=5-4", "bytes=a-b", "bytes=1-2,4-5", "items=0-1", "bytes=", "bytes=-",
                 "bytes=1-2-3", "bytes=99999999999999999999-"):
        check("ignored range " + spec, 200,
              get("/file/data.bin", b"Range: %s\r\n" % spec.encode())[0])
    for value in (etag, b"W/" + etag, b'"x", ' + etag, b"*"):
        status, headers, body = get("/file/data.bin", b"If-None-Match: %s\r\n" % value)
        check("If-None-Match %r" % value, (304, b""), (status, body))
    check("another tag", 200, get("/file/data.bin", b'If-None-Match: "x"\r\n')[0])
    since = date  # the reader lower-cases header values
    for name, fields, status in (
            ("If-Modified-Since", b"If-Modified-Since: %s\r\n" % since.encode(), 304),
            ("tag wins over date",
             b'If-None-Match: "x"\r\nIf-Modified-Since: %s\r\n' % since.encode(), 200),
            ("If-Range matches", b"Range: bytes=0-1\r\nIf-Range: %s\r\n" % etag, 206),
            ("If-Range differs", b'Range: bytes=0-1\r\nIf-Range: "x"\r\n', 200)):
        check(name, status, get("/file/data.bin", fields)[0])
    check("type", "text/html; charset=utf-8", get("/file/page.html")[1].get("content-type"))
    check("empty file", (200, "0", b""),
          (lambda r: (r[0], r[1].get("content-length"), r[2]))(get("/file/empty")))
    check("empty file, range", 416, get("/file/empty", b"Range: bytes=0-\r\n")[0])
    check("no file", 404, get("/file/missing")[0])
    check("a directory", 404, get("/file/")[0])
    check("POST", 405, ask(server, upload("/file/data.bin", b""))[0])


def helpers(server, check):
    def post(path, kind, body):
        status, _, answer = ask(server, upload(path, body, b"Content-Type: %s\r\n" % kind))
        return status, answer

    check("query", b"[a=1][a=2][b c=d&e][=]",
          ask(server, request("/query?a=1&a=2&b+c=d%26e&=&"))[2])
    check("form", (200, b"[n=a b][e=]"),
          post("/form", b"Application/X-WWW-Form-Urlencoded; charset=UTF-8", b"n=a+b&e"))
    check("not a form", 400, post("/form", b"text/plain", b"a=1")[0])
    check("cookies", b"[a=1][b=x=y][c=q][d=]",
          ask(server, request("/cookies", fields=b'Cookie: a=1; b=x=y; junk; =v\r\n'
                                                 b'Cookie: c="q";d=\r\n'))[2])
    status, headers, _ = ask(server, request("/set?sid=abc123"))
    check("set cookie", "sid=abc123; path=/; max-age=60; httponly; secure; samesite=lax",
          headers.get("set-cookie"))
    for bad in ("a%20b=1", "a=1%3B+Domain%3Devil", "a=%0d%0aX:1", "a=%22", "%3D=1"):
        status, headers, _ = ask(server, request("/set?" + bad))
        check("refused cookie " + bad, (400, None), (status, headers.get("set-cookie")))

    binary = os.urandom(3000) + b"\r\n--XyZ not a delimiter\r\n-" + os.urandom(10)
    form = (b'preamble\r\n--XyZq\r\nContent-Disposition: form-data; name="t"\r\n\r\nhello'
            b'\r\n--XyZq\r\ncontent-disposition: form-data; name="f"; filename="a \\"b\\";c.bin"'
            b'\r\nContent-Type: application/x\r\n\r\n' + binary +
            b'\r\n--XyZq\r\nContent-Disposition: form-data; name=e; filename=""\r\n\r\n'
            b'\r\n--XyZq--\r\nepilogue')
    kind = b'multipart/form-data; boundary="XyZq"'
    check("multipart", (200, b'[t|-|-|5][f|a "b";c.bin|application/x|%d][e||-|0]' % len(binary)),
          post("/parts", kind, form))
    check("no parts", (200, b""), post("/parts", kind, b"--XyZq--\r\n"))
    head = b'--XyZq\r\nContent-Disposition: form-data; name="t"\r\n'
    for name, body in (("empty", b""), ("no boundary", b"hello"), ("cut", head + b"\r\nabc"),
                       ("no end of head", head), ("junk after boundary", b"--XyZqX"),
                       ("no disposition", b"--XyZq\r\nA: b\r\n\r\nx\r\n--XyZq--"),
                       ("bad header", b"--XyZq\r\nnothing\r\n\r\nx\r\n--XyZq--"),
                       ("too many", (head + b"\r\nx\r\n") * 1001 + b"--XyZq--")):
        check("bad multipart " + name, 400, post("/parts", kind, body)[0])
    for bad in (b"multipart/form-data", b"multipart/form-data; boundary=" + b"a" * 71,
                b"text/plain"):
        check("bad type %r" % bad[:40], 400, post("/parts", bad, b"--a--")[0])
    check("address and types", b"127.0.0.1 image/jpeg application/octet-stream",
          ask(server, request("/who"))[2])


def upgrade(server, check):
    ask_to_switch = request("/ws", fields=b"Connection: keep-alive, Upgrade\r\nUpgrade: echo\r\n")
    with server.connect() as connection:
        reader = Reader(connection)
        connection.sendall(ask_to_switch)
        status, headers = reader.head()
        check("101", (101, "upgrade", "echo", None),
              (status, headers.get("connection", "").lower(), headers.get("upgrade"),
               headers.get("content-length")))
        for piece in (b"GET / HTTP/1.1\r\n\r\n", bytes(range(256))):
            connection.sendall(piece)
            check("echo", piece, reader.exactly(len(piece)))
        connection.shutdown(1)
        check("the handler closes", b"", reader.rest())
    check("no Upgrade asked", 400, ask(server, request("/ws"))[0])
    with server.connect() as connection:
        connection.sendall(ask_to_switch + b"early")
        reader = Reader(connection)
        check("data before the switch: closed", b"", reader.rest())


def run_files(command, work, check):
    folder = work / "files"
    folder.mkdir(exist_ok=True)
    data = os.urandom(200000)
    (folder / "data.bin").write_bytes(data)
    (folder / "page.html").write_bytes(b"<p>")
    (folder / "empty").write_bytes(b"")
    with Server(command, (folder,)) as server:
        files(server, folder, data, check)
        helpers(server, check)
        upgrade(server, check)
        check("still serving", 200, ask(server, request("/who"))[0])
