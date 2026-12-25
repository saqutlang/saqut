---
title: "http"
description: "Write a web server and send web requests."
---

**HTTP** is the protocol of the web. A **server** waits for requests; a **client** (a browser, or your program) sends one and gets a **response** back: a status number such as `200` (fine) or `404` (not there), some **headers** (name and value lines) and a **body** (the content). The `http` module does both sides.

**There is no HTTPS.** The server speaks plain HTTP and the client refuses `https://` addresses. To offer a site over HTTPS, put a program such as nginx in front of your server; see [HTTPS](#https).

## The smallest server

This program answers every request with `hello`. It runs until you stop it with Ctrl+C.

```saqut fragment title="first.sqt"
import { httpListen, textResponse, HttpServer, HttpExchange } from "http";

int main() {
    let server : HttpServer = httpListen("127.0.0.1", 8080) catch e {
        print(e.message);
        return 1;
    };
    print("open http://127.0.0.1:8080/");
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return 1;
        } else {
            break;
        };
        exchange.reply(textResponse(200, "hello\n")) catch e {
            print(e.message);
        };
    }
    return 0;
}
```

Start it with `saqut run first.sqt`, then open `http://127.0.0.1:8080/` in a browser.

- `httpListen(address, port)` opens the server. `127.0.0.1` means only your own computer can reach it; `0.0.0.0` opens it to the network. With port `0` the system picks a free port, and `server.port` tells which.
- `server.accept()` waits for the next request. It gives `null` after `server.close()`, so the loop ends.
- `exchange.request` is what was asked; `exchange.reply(...)` answers it.
- `struct HttpServer`<br />a listening server; `port` is the port it really got
- `struct HttpExchange`<br />one request and the way to answer it

The other examples on this page send requests to their own server, so that you can run them and see the result. `spawn serve(copy server)` runs the server in another [thread](/threads/) while `main` acts as the client.

```saqut title="once.sqt"
import { httpListen, httpGet, textResponse, HttpServer, HttpExchange, HttpResponse } from "http";

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        print("request: " + exchange.request.method + " " + exchange.request.path);
        exchange.reply(textResponse(200, "hello")) catch e {
            print(e.message);
        };
    }
}

Result<void> run() {
    let server : HttpServer = httpListen("127.0.0.1", 0)?;
    spawn serve(copy server);

    let address : string = "http://127.0.0.1:" + server.port.toString();
    let response : HttpResponse = httpGet(address + "/")?;
    print("answer: " + response.status.toString() + " " + (response.body as string));
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
request: GET /
answer: 200 hello
```

## Routing

A request has `method` (`"GET"`, `"POST"`), `path`, `query`, `headers` and `body`. Choosing an answer from them is called **routing**. It is a plain function:

```saqut title="routes.sqt"
import { httpListen, httpFetch, textResponse, headerValue, matchPath, HttpServer, HttpExchange,
         HttpRequest, HttpResponse, HttpFetch, HttpHeader } from "http";

HttpResponse route(request : HttpRequest) {
    switch (request.method + " " + request.path) {
        case "GET /":
            return textResponse(200, "home");
        case "POST /echo":
            return textResponse(200, request.body as string);
        case "GET /agent":
            return textResponse(200, headerValue(request.headers, "User-Agent") ?? "unknown");
        default:
    }
    let found : string[] = matchPath("/users/:id", request.path) ?? [];
    if (found.length == 1) {
        return textResponse(200, "user " + found[0]);
    }
    return textResponse(404, "not found");
}

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        exchange.reply(route(exchange.request)) catch e {
            print(e.message);
        };
    }
}

Result<void> ask(base : string, method : string, path : string, body : string) {
    let headers : HttpHeader[] = [{name = "User-Agent", value = "demo"}];
    let fetch : HttpFetch = {url = base + path, method = method, headers = headers,
                             body = body as byte[]};
    let response : HttpResponse = httpFetch(fetch)?;
    print(method + " " + path + " -> " + response.status.toString() + " "
          + (response.body as string));
    return;
}

Result<void> run() {
    let server : HttpServer = httpListen("127.0.0.1", 0)?;
    spawn serve(copy server);
    let base : string = "http://127.0.0.1:" + server.port.toString();
    ask(base, "GET", "/", "")?;
    ask(base, "POST", "/echo", "hi there")?;
    ask(base, "GET", "/agent", "")?;
    ask(base, "GET", "/users/42", "")?;
    ask(base, "GET", "/users/42/posts", "")?;
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
GET / -> 200 home
POST /echo -> 200 hi there
GET /agent -> 200 demo
GET /users/42 -> 200 user 42
GET /users/42/posts -> 404 not found
```

- `textResponse(status, text)` makes a plain text response.
- `headerValue(headers, name)` gives the first header of that name, in any letter case, or `null`. The names of a request's headers are in lower case.
- `matchPath("/users/:id", path)` gives the pieces that stand where the `:names` are, or `null` when the path has another shape.
- `struct HttpRequest`<br />what was asked: `method`, `path`, `query`, `headers`, `body`

`exchange.address` is the numeric address of the client (of the proxy, when there is one).

## JSON

JSON is a text format for data. The `json` module reads and writes it. Set the `Content-Type` header yourself. In a saQut string `{` and `}` are written twice.

```saqut title="json.sqt"
import { httpListen, httpFetch, textResponse, HttpServer, HttpExchange, HttpResponse, HttpHeader,
         HttpFetch } from "http";
import { parseJson, newJsonObject, Json } from "json";

Result<HttpResponse> greet(body : string) {
    let asked : Json = parseJson(body)?;
    let answer : Json = newJsonObject();
    answer.set("greeting", "hello " + asked.getString("name")?);
    let headers : HttpHeader[] = [{name = "Content-Type", value = "application/json"}];
    let response : HttpResponse = {status = 200, headers = headers,
                                   body = answer.toString()? as byte[]};
    return response;
}

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        let response : HttpResponse = greet(exchange.request.body as string) catch e {
            yield textResponse(400, e.message);
        };
        exchange.reply(response) catch e {
            print(e.message);
        };
    }
}

Result<void> send(url : string, text : string) {
    let fetch : HttpFetch = {url = url, method = "POST", body = text as byte[]};
    let response : HttpResponse = httpFetch(fetch)?;
    print(response.status.toString() + " " + (response.body as string));
    return;
}

Result<void> run() {
    let server : HttpServer = httpListen("127.0.0.1", 0)?;
    spawn serve(copy server);
    let url : string = "http://127.0.0.1:" + server.port.toString() + "/greet";
    send(url, "{{\"name\": \"Ada\"}}")?;
    send(url, "{{\"name\": 5}}")?;
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
200 {"greeting":"hello Ada"}
400 field "name": expected a string, found the number 5
```

`HttpResponse` is a [struct](/structs/) with `status`, `headers` and `body`; `HttpHeader` has `name` and `value`. The server writes `Content-Length` and `Connection` itself, and giving them is an error.

## Files

- `HttpResponse fileResponse(root : string, request : HttpRequest)`<br />answers with a file below the folder: `index.html` for a folder, 404 for what is not there or has a name starting with `.`, and only `GET` and `HEAD`. It reads the whole file into memory.

- `Result<void> replyFile(path : string)`, `Result<void> replyFile(path : string, headers : HttpHeader[])`<br />sends a file piece by piece, so a large file does not fill the memory. It also handles `Range` (a part of the file, status 206) and `ETag` / `Last-Modified` (status 304 when the client already has the file). A second argument adds headers. The path is used as it is, so never build it directly from the request.

```saqut title="files.sqt"
import { httpListen, httpFetch, fileResponse, mimeType, headerValue, HttpServer,
         HttpExchange, HttpResponse, HttpHeader, HttpFetch } from "http";
import { mkdir, writeFile } from "fs";
import { encode } from "utf8";

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        if (exchange.request.path == "/download") {
            exchange.replyFile("public/index.html") catch e {
                print(e.message);
            };
        } else if (exchange.request.path == "/report") {
            let extra : HttpHeader[] = [{name = "Content-Disposition",
                                         value = "attachment; filename=report.html"}];
            exchange.replyFile("public/index.html", extra) catch e {
                print(e.message);
            };
        } else {
            exchange.reply(fileResponse("public", exchange.request)) catch e {
                print(e.message);
            };
        }
    }
}

Result<void> show(base : string, path : string, range : string) {
    let fetch : HttpFetch = {url = base + path};
    if (range != "") {
        fetch.headers = [{name = "Range", value = range}];
    }
    let response : HttpResponse = httpFetch(fetch)?;
    print(path + " " + response.status.toString() + " "
          + (headerValue(response.headers, "Content-Type") ?? "-") + " "
          + response.body.length.toString() + " bytes");
    return;
}

Result<void> run() {
    mkdir("public")?;
    writeFile("public/index.html", encode("<h1>Welcome</h1>"))?;
    writeFile("public/.secret", encode("password"))?;

    let server : HttpServer = httpListen("127.0.0.1", 0)?;
    spawn serve(copy server);
    let base : string = "http://127.0.0.1:" + server.port.toString();
    show(base, "/", "")?;
    show(base, "/missing.css", "")?;
    show(base, "/.secret", "")?;
    show(base, "/download", "")?;
    show(base, "/download", "bytes=0-3")?;
    show(base, "/report", "")?;
    print(mimeType("photo.png"));
    print(mimeType("data.unknown"));
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
/ 200 text/html; charset=utf-8 16 bytes
/missing.css 404 text/plain; charset=utf-8 10 bytes
/.secret 404 text/plain; charset=utf-8 10 bytes
/download 200 text/html; charset=utf-8 16 bytes
/download 206 text/html; charset=utf-8 4 bytes
/report 200 text/html; charset=utf-8 16 bytes
image/png
application/octet-stream
```

- `string mimeType(path : string)`<br />the content type that the extension stands for.

## Forms

A browser sends a simple form as `application/x-www-form-urlencoded`. These two methods of a request decode it. Both give an array of `QueryPair` from the [url](/url/) module.

- `Result<QueryPair[]> formPairs()`<br />the fields of the form in the body
- `QueryPair[] queryPairs()`<br />the part of the address after `?`

```saqut title="form.sqt"
import { httpListen, httpFetch, textResponse, HttpServer, HttpExchange, HttpRequest, HttpResponse,
         HttpFetch } from "http";
import { QueryPair } from "url";

Result<string> describe(request : HttpRequest) {
    let text : string = "";
    for (const pair : QueryPair in request.queryPairs()) {
        text = text + "query " + pair.name + "=" + pair.value + "\n";
    }
    for (const pair : QueryPair in request.formPairs()?) {
        text = text + "form " + pair.name + "=" + pair.value + "\n";
    }
    return text;
}

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        let text : string = describe(exchange.request) catch e {
            yield e.message;
        };
        exchange.reply(textResponse(200, text)) catch e {
            print(e.message);
        };
    }
}

Result<void> run() {
    let server : HttpServer = httpListen("127.0.0.1", 0)?;
    spawn serve(copy server);
    let base : string = "http://127.0.0.1:" + server.port.toString();
    let fetch : HttpFetch = {url = base + "/signup?from=home+page", method = "POST",
                             body = "name=Ada+Lovelace&city=%C4%B0zmir" as byte[]};
    fetch.headers = [{name = "Content-Type", value = "application/x-www-form-urlencoded"}];
    let response : HttpResponse = httpFetch(fetch)?;
    print(response.body as string);
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
query from=home page
form name=Ada Lovelace
form city=İzmir

```

## Cookies

A **cookie** is a small value that the server asks the browser to keep and send back with later requests.

- `QueryPair[] cookies(request : HttpRequest)`<br />the cookies the client sent
- `Result<HttpHeader> setCookie(name : string, value : string, options : CookieOptions)`<br />builds the `Set-Cookie` header

`CookieOptions` has `path`, `domain`, `maxAge` (seconds), `httpOnly`, `secure` and `sameSite` (`"Strict"`, `"Lax"`, `"None"`); all may be left out.

```saqut title="cookie.sqt"
import { httpListen, httpFetch, textResponse, headerValue, cookies, setCookie, HttpServer,
         HttpExchange, HttpRequest, HttpResponse, HttpHeader, HttpFetch,
         CookieOptions } from "http";
import { QueryPair } from "url";

Result<HttpResponse> visit(request : HttpRequest) {
    for (const cookie : QueryPair in cookies(request)) {
        if (cookie.name == "visitor") {
            return textResponse(200, "welcome back, " + cookie.value);
        }
    }
    let options : CookieOptions = {path = "/", maxAge = 3600, httpOnly = true,
                                   sameSite = "Lax"};
    let response : HttpResponse = textResponse(200, "first visit");
    response.headers.push(setCookie("visitor", "ada", options)?);
    return response;
}

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        let response : HttpResponse = visit(exchange.request) catch e {
            yield textResponse(500, e.message);
        };
        exchange.reply(response) catch e {
            print(e.message);
        };
    }
}

Result<void> run() {
    let server : HttpServer = httpListen("127.0.0.1", 0)?;
    spawn serve(copy server);
    let url : string = "http://127.0.0.1:" + server.port.toString() + "/";

    let first : HttpResponse = httpFetch({url = url})?;
    print(first.body as string);
    print(headerValue(first.headers, "Set-Cookie") ?? "no cookie");

    let fetch : HttpFetch = {url = url};
    fetch.headers = [{name = "Cookie", value = "visitor=ada"}];
    let second : HttpResponse = httpFetch(fetch)?;
    print(second.body as string);

    let options : CookieOptions = {};
    setCookie("name", "two words", options) catch e {
        print(e.message);
        yield {name = "", value = ""};
    };
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
first visit
visitor=ada; Path=/; Max-Age=3600; HttpOnly; SameSite=Lax
welcome back, ada
setCookie "name": the value holds a space, quote, comma, semicolon, backslash or control byte
```

A value with a space or a semicolon must be encoded first, for example with `urlEncode` from [encoding](/encoding/).

## File upload

A form with a file field sends `multipart/form-data`. `parseMultipart(request)` splits it into `FormPart` values: `name`, `fileName` and `contentType` (both may be `null`) and `data` (bytes). At most 1000 parts.

```saqut title="multipart.sqt"
import { httpListen, httpFetch, textResponse, parseMultipart, HttpServer, HttpExchange,
         HttpRequest, HttpResponse, HttpFetch, FormPart } from "http";

Result<string> describe(request : HttpRequest) {
    let text : string = "";
    for (const part : FormPart in parseMultipart(request)?) {
        text = text + part.name + " file=" + (part.fileName ?? "-")
            + " type=" + (part.contentType ?? "-") + " data=" + (part.data as string) + "\n";
    }
    return text;
}

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        let text : string = describe(exchange.request) catch e {
            yield e.message;
        };
        exchange.reply(textResponse(200, text)) catch e {
            print(e.message);
        };
    }
}

// What a browser sends for a form with a text field and a file field.
string formBody(mark : string) {
    let head : string = "--" + mark + "\r\nContent-Disposition: form-data; ";
    return head + "name=\"title\"\r\n\r\nholiday\r\n"
        + head + "name=\"photo\"; filename=\"sea.txt\"\r\n"
        + "Content-Type: text/plain\r\n\r\nwaves\r\n"
        + "--" + mark + "--\r\n";
}

Result<void> run() {
    let server : HttpServer = httpListen("127.0.0.1", 0)?;
    spawn serve(copy server);
    let fetch : HttpFetch = {url = "http://127.0.0.1:" + server.port.toString() + "/upload",
                             method = "POST", body = formBody("XYZ") as byte[]};
    fetch.headers = [{name = "Content-Type", value = "multipart/form-data; boundary=XYZ"}];
    let response : HttpResponse = httpFetch(fetch)?;
    print(response.body as string);
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
title file=- type=- data=holiday
photo file=sea.txt type=text/plain data=waves

```

`parseMultipart` works on a body that is in memory. For large files, send the file as the body of a `PUT` and read it in pieces (see Limits below).

## A response in pieces

`exchange.start(status, headers)` sends the status and headers at once and returns an `HttpBody`. Then `body.write(data)` sends a piece and `body.close()` ends it. This suits live updates. `write` returns an error when the client has gone. A connection with nothing written for 60 seconds is closed.

```saqut title="stream.sqt"
import { httpListen, httpOpen, HttpServer, HttpExchange, HttpHeader, HttpBody,
         HttpIncoming } from "http";
import { sleep } from "thread";

Result<void> count(exchange : HttpExchange) {
    let headers : HttpHeader[] = [{name = "Content-Type", value = "text/plain"}];
    let body : HttpBody = exchange.start(200, headers)?;
    for (let i : int = 1; i <= 3; i += 1) {
        body.write(("part " + i.toString() + "\n") as byte[])?;
        sleep(100);
    }
    body.close()?;
    return;
}

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        count(exchange) catch e {
            print(e.message);
        };
    }
}

Result<void> run() {
    let server : HttpServer = httpListen("127.0.0.1", 0)?;
    spawn serve(copy server);
    let incoming : HttpIncoming = httpOpen(
        {url = "http://127.0.0.1:" + server.port.toString() + "/"})?;
    print(incoming.status);
    let all : string = "";
    while (true) {
        let part : byte[] = incoming.read(65536)?;
        if (part.isEmpty()) {
            break;
        }
        all = all + (part as string);
    }
    incoming.close();
    print(all);
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
200
part 1
part 2
part 3

```

## Limits

`httpListen` has sensible limits. To change them, give an `HttpServerOptions`; every field may be left out.

| Field | Meaning | Default |
|---|---|---|
| `maxBody` | bytes of a request body | 1 MiB |
| `maxHeaderBytes` | bytes of the header section | 64 KiB |
| `requestTimeout` | milliseconds for a whole request; with `streamBodies` also for one `read` | 30000 |
| `idleTimeout` | milliseconds a kept connection may stay quiet | 60000 |
| `maxConnections` | connections open at once | 1024 |
| `streamBodies` | `accept` returns before the body arrives; read it with `exchange.read(max)` | false |

A request over a limit is answered by the server and never reaches your program. You must answer a request within 60 seconds, or the connection is closed. If the thread that holds the request dies of a panic, there is no 60 second wait: the client gets `500` at once ([what stops when](/what-stops-when/)).

```saqut title="limits.sqt"
import { httpListen, httpFetch, textResponse, HttpServer, HttpExchange, HttpResponse, HttpFetch,
         HttpServerOptions } from "http";

Result<long> receive(exchange : HttpExchange) {
    let total : long = 0;
    while (true) {
        let part : byte[] = exchange.read(4096)?;
        if (part.isEmpty()) {
            break;
        }
        total += part.length as long;
    }
    return total;
}

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        let size : long = receive(exchange) catch e {
            print(e.message);
            yield -1 as long;
        };
        exchange.reply(textResponse(200, size.toString() + " bytes")) catch e {
            print(e.message);
        };
    }
}

Result<void> send(url : string, size : int) {
    let data : byte[] = byte.create(size);
    let fetch : HttpFetch = {url = url, method = "PUT", body = data};
    let response : HttpResponse = httpFetch(fetch)?;
    print(response.status.toString() + " " + (response.body as string).trim());
    return;
}

Result<void> run() {
    let options : HttpServerOptions = {streamBodies = true, maxBody = 100000,
                                       requestTimeout = 5000};
    let server : HttpServer = httpListen("127.0.0.1", 0, options)?;
    spawn serve(copy server);
    let url : string = "http://127.0.0.1:" + server.port.toString() + "/";
    send(url, 50000)?;
    send(url, 200000)?;
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
200 50000 bytes
413 the body is too large
```

## Taking over the connection

Some protocols, such as WebSocket, start as an HTTP request and then use the connection for their own messages. `exchange.upgrade(headers)` answers `101 Switching Protocols` and returns a [`net`](/net/) `Connection`. The library provides only the connection, not WebSocket itself.

```saqut title="upgrade.sqt"
import { httpListen, HttpServer, HttpExchange, HttpHeader } from "http";
import { tcpConnect, Connection } from "net";

Result<void> talk(exchange : HttpExchange) {
    let headers : HttpHeader[] = [{name = "Upgrade", value = "echo"}];
    let connection : Connection = exchange.upgrade(headers)?;
    let data : byte[] = connection.read(100)?;
    connection.write(data)?;
    connection.close();
    return;
}

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        talk(exchange) catch e {
            print(e.message);
        };
    }
}

Result<void> run() {
    let server : HttpServer = httpListen("127.0.0.1", 0)?;
    spawn serve(copy server);
    let client : Connection = tcpConnect("127.0.0.1", server.port, 5000)?;
    client.write(("GET / HTTP/1.1\r\nHost: localhost\r\nUpgrade: echo\r\n"
                  + "Connection: Upgrade\r\n\r\n") as byte[])?;
    let answer : string = client.read(1000)? as string;
    print(answer.split("\r\n")[0]);
    client.write("ping" as byte[])?;
    print(client.read(100)? as string);
    client.close();
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
HTTP/1.1 101 Switching Protocols
ping
```

## The client

- `Result<HttpResponse> httpGet(url : string)`<br />gets an address
- `Result<HttpResponse> httpFetch(fetch : HttpFetch)`<br />any request; collects the whole response
- `Result<HttpIncoming> httpOpen(fetch : HttpFetch)`<br />returns when the headers are there; read the body with `read(max)` and then `close()`

A status such as 404 is not an error; look at `response.status`.

`HttpFetch` has `url` (needed), `method` (`"GET"`), `headers`, `body`, `timeout` (milliseconds, 30000), `maxRedirects` (5) and `maxBody` (16 MiB, for `httpFetch`). The library writes `Host`, `Content-Length`, `Connection`, `Transfer-Encoding`, `Upgrade` and `Expect`; do not give them. An `HttpIncoming` has `status`, `headers` and `url` (the address after redirects). The `httpOpen` example is in "A response in pieces" above; use it for large downloads.

A **redirect** is an answer that says "look at another address". The client follows up to `maxRedirects` of them.

```saqut title="redirect.sqt"
import { httpListen, httpFetch, fileResponse, headerValue, HttpServer, HttpExchange,
         HttpResponse, HttpFetch } from "http";
import { mkdir, writeFile } from "fs";
import { encode } from "utf8";

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        exchange.reply(fileResponse("public", exchange.request)) catch e {
            print(e.message);
        };
    }
}

Result<void> run() {
    mkdir("public")?;
    mkdir("public/docs")?;
    writeFile("public/docs/index.html", encode("the docs"))?;

    let server : HttpServer = httpListen("127.0.0.1", 0)?;
    spawn serve(copy server);
    let url : string = "http://127.0.0.1:" + server.port.toString() + "/docs";

    let followed : HttpResponse = httpFetch({url = url})?;
    print(followed.status.toString() + " " + (followed.body as string));

    let fetch : HttpFetch = {url = url, maxRedirects = 0};
    let raw : HttpResponse = httpFetch(fetch)?;
    print(raw.status.toString() + " " + (headerValue(raw.headers, "Location") ?? "-"));
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
200 the docs
301 ./docs/
```

## Errors

```saqut title="errors.sqt"
import { httpGet, httpFetch, HttpResponse, HttpFetch } from "http";

void attempt(url : string) {
    let response : HttpResponse = httpGet(url) catch e {
        print(e.message);
        return;
    };
    print(response.status);
}

int main() {
    attempt("https://example.com/");
    attempt("127.0.0.1:8080");
    attempt("http://127.0.0.1:1/");
    return 0;
}
```

```text output
httpFetch "https://example.com/": https is not supported; put a proxy that speaks TLS (such as nginx) between this program and the server and use http://
httpFetch "127.0.0.1:8080": parseUrl: expected `scheme://` at the start of "127.0.0.1:8080"
httpFetch "http://127.0.0.1:1/": Connection refused
```

The server functions return errors in the same way: `httpListen` when the port is taken, `reply` when a header is not allowed or the client has gone.

## HTTPS

saQut does not encrypt. To serve HTTPS, let nginx hold the certificate and pass requests to your program on `127.0.0.1`. A minimal configuration, with your own names and certificate paths:

```nginx
server {
    listen 443 ssl;
    server_name example.com;
    ssl_certificate     /etc/ssl/example.pem;
    ssl_certificate_key /etc/ssl/example.key;

    location / {
        proxy_pass http://127.0.0.1:8080;
    }
}
```

Behind a proxy, `exchange.address` is the address of the proxy.

For an outgoing `https://` request, the same idea applies: a local proxy that speaks TLS, and `http://` from your program to it.

## Common mistake

Giving your own `Content-Length`. The server writes that header, so `reply` refuses the response. The request can still be answered:

```saqut title="mistake.sqt"
import { httpListen, httpGet, textResponse, HttpServer, HttpExchange, HttpResponse } from "http";

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        let response : HttpResponse = textResponse(200, "hi");
        response.headers.push({name = "Content-Length", value = "2"});
        exchange.reply(response) catch e {
            print(e.message);
            exchange.reply(textResponse(500, "server error")) catch f {
                print(f.message);
            };
        };
    }
}

int main() {
    let server : HttpServer = httpListen("127.0.0.1", 0) catch e {
        print(e.message);
        return 1;
    };
    spawn serve(copy server);
    let response : HttpResponse = httpGet("http://127.0.0.1:" + server.port.toString() + "/")
        catch e {
            print(e.message);
            return 1;
        };
    print(response.status);
    server.close();
    return 0;
}
```

```text output
reply: header `Content-Length` is written by the library
500
```

Leave the header out.

## Exercise

Add a route `GET /square/:n` that answers with `n` times `n`, and 400 when `n` is not a number.

<details>
<summary>Answer</summary>

```saqut title="square.sqt"
import { httpListen, httpGet, textResponse, matchPath, HttpServer, HttpExchange, HttpRequest,
         HttpResponse } from "http";

HttpResponse route(request : HttpRequest) {
    let found : string[] = matchPath("/square/:n", request.path) ?? [];
    if (found.length != 1) {
        return textResponse(404, "not found");
    }
    let n : int = int.parse(found[0]) catch e {
        return textResponse(400, "not a number");
    };
    return textResponse(200, (n * n).toString());
}

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        exchange.reply(route(exchange.request)) catch e {
            print(e.message);
        };
    }
}

Result<void> ask(url : string) {
    let response : HttpResponse = httpGet(url)?;
    print(response.status.toString() + " " + (response.body as string));
    return;
}

Result<void> run() {
    let server : HttpServer = httpListen("127.0.0.1", 0)?;
    spawn serve(copy server);
    let base : string = "http://127.0.0.1:" + server.port.toString();
    ask(base + "/square/12")?;
    ask(base + "/square/dozen")?;
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
200 144
400 not a number
```

</details>

Next: [net](/net/).
