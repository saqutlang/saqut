---
title: "http"
description: "Write a web server and send web requests."
tableOfContents:
  maxHeadingLevel: 4
---

**HTTP** is the protocol of the web. A **server** waits for requests; a **client** (a browser, or your program) sends one and gets a **response** back: a status number such as `200` (fine) or `404` (not there), some **headers** (name and value lines) and a **body** (the content). The `http` module does both sides.

**HTTPS** is HTTP over an encrypted connection. The client fetches `https://` addresses, and the server speaks HTTPS when you give it a certificate and its key. See [HTTPS](#https).

*New in 2.0.1.* Version 2.0.0 has no HTTPS: it refuses `https://` addresses.

## Quick answers

| I want to… | Use |
|---|---|
| write a web server | [`httpListen`](/http/#httplisten), [`HttpServer.accept`](/http/#httpserveraccept) |
| answer a request | [`HttpExchange.reply`](/http/#httpexchangereply), [`textResponse`](/http/#textresponse) |
| fetch a web address | [`httpGet`](/http/#httpget) |
| send any request | [`httpFetch`](/http/#httpfetch) |
| serve files from a folder | [`fileResponse`](/http/#fileresponse) |
| download something large in pieces | [`httpOpen`](/http/#httpopen) |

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

- `httpListen(address, port)` opens the server ([reference](/http/#httplisten)).
- `server.accept()` waits for the next request. When it gives `null`, the loop ends ([reference](/http/#httpserveraccept)).
- `exchange.request` is what was asked; `exchange.reply(...)` answers it ([reference](/http/#httpexchange)).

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

## Reference

Every name the `http` module exports. A name is imported like this:
`import { httpListen, HttpServer } from "http";`. Methods need no import. A function whose
result is a `Result` can fail; [errors](/errors/) shows how to handle that with `catch` and `?`.

**Error types**: an entry names the `type` of its [error](/errors/). "The system's reason" means the type follows what the operating system reports (`NotFound`, `AlreadyExists`, `PermissionDenied`, `InvalidArgument`, `Closed`, `ConnectionFailed`, `TimedOut`, `LimitReached`, `Unsupported` or `Other`), and `e.code` holds its name, such as `"ENOENT"`.

### httpListen

```saqut signature
Result<HttpServer> httpListen(
    address : string,
    port : int
)
Result<HttpServer> httpListen(
    address : string,
    port : int,
    options : HttpServerOptions
)
```

Opens a web server. It listens at once and receives requests in the background; take them with
[`accept`](/http/#httpserveraccept).

**Parameters**

- **address** (`string`): the numeric IP address to listen on. `"127.0.0.1"` accepts only your own computer, `"0.0.0.0"` the whole network. A name such as `"localhost"` is not accepted.
- **port** (`int`): 0 to 65535. With `0` the system picks a free port; read it from `server.port`.
- **options** ([`HttpServerOptions`](/http/#httpserveroptions), may be left out): limits for clients. Left out, every limit has its default.

**Returns**: an [`HttpServer`](/http/#httpserver).

**Errors**

- The address is not a numeric IP address, or the port is outside 0 to 65535.
- A field of `options` is below its smallest value.
- The system refuses, for example because the port is already in use.

**Error type**: `InvalidArgument` for a bad address, port or option; otherwise the system's reason.

### HttpServerOptions

```saqut signature
struct HttpServerOptions {
    maxBody : opt<int>;
    maxHeaderBytes : opt<int>;
    requestTimeout : opt<int>;
    idleTimeout : opt<int>;
    maxConnections : opt<int>;
    streamBodies : opt<bool>;
    certificate : opt<byte[]>;
    key : opt<byte[]>;
}
```

The limits of a server, and its certificate. Every field may be left out. A request over a limit is answered by the
server itself and never reaches your program.

**Fields**

- **maxBody** (`opt<int>`, default 1 MiB, at least 0): bytes of a request body, also with `streamBodies`. A larger one gets status 413.
- **maxHeaderBytes** (`opt<int>`, default 64 KiB, at least 64): bytes of the header section. A larger one gets status 431.
- **requestTimeout** (`opt<int>`, default 30000, at least 1): milliseconds a whole request may take to arrive. A request that is late gets status 408. With `streamBodies` it is also the longest wait for more of the body.
- **idleTimeout** (`opt<int>`, default 60000, at least 1): milliseconds a connection may stay quiet after a response before it is closed.
- **maxConnections** (`opt<int>`, default 1024, at least 1): connections open at once. More clients wait.
- **streamBodies** (`opt<bool>`, default `false`): `true` makes `accept` return before the body has arrived; read it with [`read`](/http/#httpexchangeread).
- **certificate** (`opt<byte[]>`, default none): the server's certificate in PEM form, the content of the file, not its path. New in 2.0.1. Certificates that lie between it and the one your visitors trust follow it in the same text.
- **key** (`opt<byte[]>`, default none): the private key of that certificate in PEM form, without a password. New in 2.0.1.

With `certificate` and `key` the server speaks HTTPS only; with neither, plain HTTP. See [A server over HTTPS](#a-server-over-https).

Two limits cannot be changed: a request has at most 100 header lines (else 431) and its first
line at most 8000 bytes (else 414).

### HttpServer

```saqut signature
struct HttpServer {
    id : long;
    port : int;
}
```

A listening server, made by [`httpListen`](/http/#httplisten).

**Fields**

- **id** (`long`): the number the library uses for this server. Do not change it.
- **port** (`int`): the port the server really listens on.

#### HttpServer.accept

```saqut signature
Result<opt<HttpExchange>> accept()
```

Waits for the next request from any client.

**Returns**: an [`HttpExchange`](/http/#httpexchange), or `null` once the server is closed.

**Errors**: none at present. The type is a `Result`, so a `catch` is still required.

You have 60 seconds to answer an exchange; after that its connection is closed. If the thread
that holds it dies of a panic before answering, the client gets status 500 at once
([what stops when](/what-stops-when/)).

#### HttpServer.close

```saqut signature
void close()
```

Stops the server. A waiting `accept` returns `null`. Requests that you have already accepted can
still be answered.

#### HttpServer.setCertificate

```saqut signature
Result<void> setCertificate(
    certificate : byte[],
    key : byte[]
)
```

*New in 2.0.1.*

Gives a running HTTPS server another certificate and key. See [A new certificate](#a-new-certificate).

**Parameters**

- **certificate** (`byte[]`): the certificate in PEM form, the content of the file
- **key** (`byte[]`): the private key of that certificate in PEM form

**Errors**: The texts cannot be used, the key does not fit, the server is a plain HTTP server, or it is closed. The server keeps the certificate it had.

### HttpExchange

```saqut signature
struct HttpExchange {
    id : long;
    request : HttpRequest;
    address : string;
}
```

One request and the way to answer it, made by [`accept`](/http/#httpserveraccept). It is
answered once: with `reply`, `replyFile`, `start` or `upgrade`.

**Fields**

- **id** (`long`): the number the library uses for this exchange. Do not change it.
- **request** ([`HttpRequest`](/http/#httprequest)): what the client asked.
- **address** (`string`): the numeric address of the client. Behind a proxy it is the address of the proxy.

#### HttpExchange.reply

```saqut signature
Result<void> reply(response : HttpResponse)
```

Sends the whole response. The server writes `Content-Length` and `Connection` itself. For a
`HEAD` request and for status 204 and 304 no body is sent.

**Parameters**

- **response** ([`HttpResponse`](/http/#httpresponse)): status, headers and body.

**Errors**

- The status is outside 200 to 599.
- A header name is not valid, or a value holds a control character such as a line break.
- The headers include `Content-Length`, `Connection` or `Transfer-Encoding`.
- The exchange is already answered, or its 60 seconds are over.
- Another thread is reading the request body.
- The response cannot be sent, for example because the client has gone.

After an error about the status or a header the exchange can still be answered.

**Error type**: `InvalidArgument` for a status, header or length that is not allowed, `Closed` when it is already answered or the client has gone; otherwise the system's reason.

#### HttpExchange.read

```saqut signature
Result<byte[]> read(max : int)
```

Reads the next piece of the request body. It works only on a server with `streamBodies`;
otherwise the body is already in `request.body`.

**Parameters**

- **max** (`int`): the largest number of bytes to return, at least 1.

**Returns**: the bytes; an empty array when the body has ended.

**Errors**

- The value of `max` is below 1.
- The server does not have `streamBodies`.
- The exchange is already answered, or another thread is reading the body.
- The client stops sending or closes the connection before the body is complete.
- The body is not valid or is larger than `maxBody`.

**Error type**: `InvalidArgument` for a bad `max` or without `streamBodies`, `Closed` when it is answered or the client has gone; otherwise the system's reason.

#### HttpExchange.start

```saqut signature
Result<HttpBody> start(
    status : int,
    headers : HttpHeader[]
)
```

Sends the status and headers now and lets you send the body in pieces. Without a
`Content-Length` header the body may have any length. With one, you must write exactly that many
bytes.

**Parameters**

- **status** (`int`): 200 to 599.
- **headers** (`HttpHeader[]`): the response headers. `Connection` and `Transfer-Encoding` are not allowed.

**Returns**: an [`HttpBody`](/http/#httpbody).

**Errors**

- The status or a header is not allowed (as for [`reply`](/http/#httpexchangereply)), or `Content-Length` is not a number. The exchange can still be answered.
- The exchange is already answered, or another thread is reading the request body.
- The headers cannot be sent.

**Error type**: `InvalidArgument` for a status, header or length that is not allowed, `Closed` when it is already answered or the client has gone; otherwise the system's reason.

#### HttpExchange.replyFile

```saqut signature
Result<void> replyFile(
    path : string,
    headers : HttpHeader[]
)
Result<void> replyFile(path : string)
```

Sends a file as the response, piece by piece, so a large file does not fill the memory. It
answers `GET` and `HEAD`; another method gets status 405. It also handles `Range` (status 206,
or 416 for a range outside the file) and `ETag` and `Last-Modified` (status 304 when the client
already has the file).

**Parameters**

- **path** (`string`): the file. It is used as it is, so never build it directly from the request; [`fileResponse`](/http/#fileresponse) checks the path for you.
- **headers** (`HttpHeader[]`, may be left out): headers to add. A `Content-Type` here replaces the one taken from the file extension. Do not give `Content-Length`.

**Errors**

- There is no file at `path`, or the file cannot be read. When there is no file at `path`, the exchange can still be answered.
- A header is not allowed.
- The exchange is already answered, or the client has gone.

**Error type**: `NotFound` when there is no file at the path, `InvalidArgument` when the path is not a file or a status or header is not allowed; otherwise the system's reason.

#### HttpExchange.upgrade

```saqut signature
Result<Connection> upgrade(
    headers : HttpHeader[]
)
```

Answers `101 Switching Protocols` and hands the connection to you. The library writes
`Connection: Upgrade`.

**Parameters**

- **headers** (`HttpHeader[]`): the response headers, with `Upgrade` among them.

**Returns**: a [`net`](/net/) `Connection`. You read, write and close it.

**Errors**

- The request does not have both `Upgrade` and `Connection: upgrade`. The exchange can still be answered.
- A header is not allowed.
- The client sent data before the answer.
- The exchange is already answered, or the client has gone.

**Error type**: `InvalidData` when the request does not ask for it; otherwise the system's reason.

### HttpBody

```saqut signature
struct HttpBody {
    id : long;
}
```

The body of a response that [`start`](/http/#httpexchangestart) began. The connection is closed
when nothing is written for 60 seconds.

**Fields**

- **id** (`long`): the number the library uses for this body. Do not change it.

#### HttpBody.write

```saqut signature
Result<void> write(data : byte[])
```

Sends a piece of the body at once. It waits while the client does not take the data. After a
`HEAD` request nothing is sent.

**Parameters**

- **data** (`byte[]`): the bytes to send.

**Errors**

- The client has gone.
- The body is closed, or its 60 seconds are over.
- The pieces are longer than the declared `Content-Length`.
- The status is 204 or 304, which have no body.
- Another thread is writing the body.

**Error type**: `InvalidArgument` for more than the declared length, `Closed` when the body is closed or the client has gone; otherwise the system's reason.

#### HttpBody.close

```saqut signature
Result<void> close()
```

Ends the body. Always call it.

**Errors**

- Fewer bytes were written than the declared `Content-Length`; the connection is closed.
- The body is already closed, or another thread is writing it.
- The end cannot be sent, for example because the client has gone.

**Error type**: `Closed` when it is already closed or the client has gone; otherwise the system's reason.

### HttpRequest

```saqut signature
struct HttpRequest {
    method : string;
    path : string;
    query : string;
    headers : HttpHeader[];
    body : byte[];
}
```

A request that passed the server's checks.

**Fields**

- **method** (`string`): for example `"GET"` or `"POST"`.
- **path** (`string`): the path of the address, percent decoded. It never holds a `..` part.
- **query** (`string`): the part after `?`, as the client sent it, without the `?`.
- **headers** (`HttpHeader[]`): the headers; their names are in lower case.
- **body** (`byte[]`): the content. It is empty on a server with `streamBodies`.

#### HttpRequest.queryPairs

```saqut signature
QueryPair[] queryPairs()
```

Splits and decodes `query`. A `+` becomes a space.

**Returns**: an array of `QueryPair` (`name`, `value`) from the [url](/url/) module. A name without `=` has an empty value.

#### HttpRequest.formPairs

```saqut signature
Result<QueryPair[]> formPairs()
```

Decodes the body of a simple browser form.

**Returns**: an array of `QueryPair` (`name`, `value`) from the [url](/url/) module.

**Errors**: the `Content-Type` of the request is not `application/x-www-form-urlencoded`.

**Error type**: `InvalidData`.

### HttpResponse

```saqut signature
struct HttpResponse {
    status : int;
    headers : HttpHeader[];
    body : byte[];
}
```

A status, headers and a body. You build one for [`reply`](/http/#httpexchangereply), and
[`httpFetch`](/http/#httpfetch) gives you one.

**Fields**

- **status** (`int`): for example 200 or 404.
- **headers** (`HttpHeader[]`): the headers. In a response the client received, their names are in lower case.
- **body** (`byte[]`): the content.

### HttpHeader

```saqut signature
struct HttpHeader {
    name : string;
    value : string;
}
```

One header line.

**Fields**

- **name** (`string`): for example `"Content-Type"`.
- **value** (`string`): the text after the name.

### textResponse

```saqut signature
HttpResponse textResponse(
    status : int,
    text : string
)
```

Makes a plain text response in UTF-8. It does not check the status; `reply` does.

**Parameters**

- **status** (`int`): the status number.
- **text** (`string`): the body.

**Returns**: an `HttpResponse` with `Content-Type: text/plain; charset=utf-8`.

### headerValue

```saqut signature
opt<string> headerValue(
    headers : HttpHeader[],
    name : string
)
```

Looks for a header by name. Upper and lower case letters are the same.

**Parameters**

- **headers** (`HttpHeader[]`): the headers to search.
- **name** (`string`): the header name.

**Returns**: the value of the first header with that name, or `null`.

### matchPath

```saqut signature
opt<string[]> matchPath(
    pattern : string,
    path : string
)
```

Compares a path with a pattern. A part of the pattern that starts with `:` matches any one part
of the path that is not empty.

**Parameters**

- **pattern** (`string`): for example `"/users/:id"`.
- **path** (`string`): the path of the request.

**Returns**: the parts of the path that stand where the `:names` are, in order, or `null` when the path does not fit. `"/a"` and `"/a/"` are different.

### mimeType

```saqut signature
string mimeType(path : string)
```

Gives the content type for a file name, from its extension.

**Parameters**

- **path** (`string`): a file name or path.

**Returns**: the content type; text types end with `; charset=utf-8`. An unknown extension gives `application/octet-stream`.

### fileResponse

```saqut signature
HttpResponse fileResponse(
    root : string,
    request : HttpRequest
)
```

Makes a response from a file below a folder, for a whole static site. A folder gives its
`index.html`; an address of a folder without the final `/` gets status 301 to the address with
it. The file is read into memory as a whole. Symbolic links are followed, also out of the folder.

**Parameters**

- **root** (`string`): the folder. `""` is the current folder.
- **request** (`HttpRequest`): its `path` picks the file, its `method` must be `GET` or `HEAD`.

**Returns**: status 200 with the file; 404 when it is not there, cannot be read or has a name that starts with `.`; 405 for another method.

### cookies function

```saqut signature
QueryPair[] cookies(request : HttpRequest)
```

Reads the cookies the client sent. The values are not decoded; quotes around a value are removed.

**Parameters**

- **request** (`HttpRequest`): the request.

**Returns**: an array of `QueryPair` (`name`, `value`) from the [url](/url/) module, in the order sent.

### CookieOptions

```saqut signature
struct CookieOptions {
    path : opt<string>;
    domain : opt<string>;
    maxAge : opt<int>;
    httpOnly : opt<bool>;
    secure : opt<bool>;
    sameSite : opt<string>;
}
```

The attributes of a cookie. Every field may be left out; then the attribute is not written.

**Fields**

- **path** (`opt<string>`): the paths the browser sends the cookie to.
- **domain** (`opt<string>`): the host names the browser sends it to.
- **maxAge** (`opt<int>`): seconds the browser keeps it.
- **httpOnly** (`opt<bool>`, default `false`): scripts in the page cannot read it.
- **secure** (`opt<bool>`, default `false`): the browser sends it only over HTTPS.
- **sameSite** (`opt<string>`): `"Strict"`, `"Lax"` or `"None"`.

### setCookie

```saqut signature
Result<HttpHeader> setCookie(
    name : string,
    value : string,
    options : CookieOptions
)
```

Builds the `Set-Cookie` header. Add it to the headers of a response.

**Parameters**

- **name** (`string`): the cookie name.
- **value** (`string`): the value; it may be empty.
- **options** (`CookieOptions`): the attributes.

**Returns**: an `HttpHeader`.

**Errors**

- The name is not valid.
- The value holds a space, quote, comma, semicolon, backslash, control byte or a letter outside ASCII. Encode it first.
- The `path` or `domain` option holds a character that is not allowed.
- The `sameSite` option is not one of the three words.

**Error type**: `InvalidArgument`.

### FormPart

```saqut signature
struct FormPart {
    name : string;
    fileName : opt<string>;
    contentType : opt<string>;
    data : byte[];
}
```

One field of a `multipart/form-data` body.

**Fields**

- **name** (`string`): the name of the form field.
- **fileName** (`opt<string>`): the file name; `null` for a field that is not a file.
- **contentType** (`opt<string>`): the content type of the part, or `null`.
- **data** (`byte[]`): the content.

### parseMultipart

```saqut signature
Result<FormPart[]> parseMultipart(
    request : HttpRequest
)
```

Splits the body of a form with a file field. It works on `request.body`; on a server with
`streamBodies`, read the body first and put it there.

**Parameters**

- **request** (`HttpRequest`): the request.

**Returns**: an array of [`FormPart`](/http/#formpart), at most 1000.

**Errors**

- The `Content-Type` is not `multipart/form-data`, or its boundary is missing or longer than 70 bytes.
- The body is cut off or badly formed.
- There are more than 1000 parts, or the headers of a part are longer than 8192 bytes.

**Error type**: `InvalidData`.

### HttpFetch struct

```saqut signature
struct HttpFetch {
    url : string;
    method : opt<string>;
    headers : opt<HttpHeader[]>;
    body : opt<byte[]>;
    timeout : opt<int>;
    maxRedirects : opt<int>;
    maxBody : opt<int>;
    certificates : opt<byte[]>;
}
```

What the client should ask for. Only `url` is needed.

**Fields**

- **url** (`string`): an `http://` or `https://` address.
- **method** (`opt<string>`, default `"GET"`): the method. `CONNECT` is not allowed.
- **headers** (`opt<HttpHeader[]>`, default none): headers to send. `Host`, `Content-Length`, `Connection`, `Transfer-Encoding`, `Upgrade` and `Expect` are written by the library and must not be given.
- **body** (`opt<byte[]>`, default empty): the content to send.
- **timeout** (`opt<int>`, default 30000): milliseconds, more than 0.
- **maxRedirects** (`opt<int>`, default 5): how many redirects are followed, 0 or more. With `0` the redirect itself is returned.
- **maxBody** (`opt<int>`, default 16 MiB, 0 or more): the largest body that `httpFetch` collects. `httpOpen` does not use it.
- **certificates** (`opt<byte[]>`, default none): further certificates to trust for an `https://` address, in PEM form (the content of the file, not its path), for a server with a certificate of its own. New in 2.0.1. See [HTTPS](#https).

### httpGet

```saqut signature
Result<HttpResponse> httpGet(url : string)
```

Gets an address with `GET`. It is `httpFetch` with only `url` set.

**Parameters**

- **url** (`string`): an `http://` or `https://` address.

**Returns**: an `HttpResponse`.

**Errors**: those of [`httpFetch`](/http/#httpfetch); the message starts with `httpFetch`.

### httpFetch

```saqut signature
Result<HttpResponse> httpFetch(
    fetch : HttpFetch
)
```

Sends a request and collects the whole response. A status such as 404 is not an error.
`timeout` bounds everything together.

A **redirect** is a response that says "look at another address" (status 301, 302, 303, 307 or
308). The client follows it. After 303, and after 301 or 302 to a `POST`, the next request is a
`GET` without a body. `Authorization`, `Cookie` and `Proxy-Authorization` are not sent on to
another host or port, or from `http://` to `https://`. A redirect from `https://` to `http://`
is not followed: it is an error.

**Parameters**

- **fetch** (`HttpFetch`): the request.

**Returns**: an `HttpResponse`.

**Errors**

- The address cannot be read, is not `http://` or `https://`, or holds a user name or a `%` in the host.
- Over HTTPS: the server's certificate is not accepted, the server has nothing newer than TLS 1.1, the connection ends before the response is complete, or [OpenSSL](#https) is not installed.
- An `https://` address redirects to an `http://` address.
- The method, a header, `timeout`, `maxRedirects` or `maxBody` (negative) is not allowed.
- The host is not found, the connection is refused or breaks, or the response is not valid HTTP.
- The time is over.
- There are more redirects than `maxRedirects`.
- The body is larger than `maxBody`.

**Error type**: `InvalidArgument` for a bad method or option, such as a negative `maxBody`, `Unsupported` for other schemes and for a redirect from `https://` to `http://`, `ConnectionFailed` for a certificate or a TLS failure, `InvalidData` for an address that cannot be read, `NotFound` for an unknown host or when OpenSSL is missing, `TimedOut` when the time is over, `LimitReached` for too many redirects or too large a body; otherwise the system's reason.

### HttpIncoming

```saqut signature
struct HttpIncoming {
    id : long;
    status : int;
    headers : HttpHeader[];
    url : string;
    session : opt<HttpSsl>;
}
```

A response whose body you have not read yet, made by [`httpOpen`](/http/#httpopen).

**Fields**

- **id** (`long`): the number the library uses for this response. Do not change it.
- **status** (`int`): the status number.
- **headers** (`HttpHeader[]`): the headers; their names are in lower case.
- **url** (`string`): the address after the redirects.
- **session** (`opt<HttpSsl>`): used by the library for an `https://` response. Do not change it. New in 2.0.1.

#### HttpIncoming.read

```saqut signature
Result<byte[]> read(max : int)
```

Reads the next piece of the body.

**Parameters**

- **max** (`int`): the largest number of bytes to return, at least 1.

**Returns**: the bytes; an empty array when the body has ended.

**Errors**

- The value of `max` is below 1.
- The response is closed, or another thread is reading it.
- Nothing arrives within `timeout`, or the connection breaks before the body is complete.

**Error type**: `InvalidArgument` for a bad `max`, `Closed` for a closed response, `TimedOut` when nothing arrives in time, `InvalidData` for a broken response; otherwise the system's reason.

#### HttpIncoming.close

```saqut signature
void close()
```

Ends the response. A connection whose body was not read to the end is closed.

### httpOpen

```saqut signature
Result<HttpIncoming> httpOpen(
    fetch : HttpFetch
)
```

Sends a request and returns as soon as the headers of the response are there. Use it for large
downloads. Redirects are followed as by `httpFetch`. `timeout` bounds the wait for the headers
and then every `read` separately. Close what you open.

**Parameters**

- **fetch** (`HttpFetch`): the request.

**Returns**: an [`HttpIncoming`](/http/#httpincoming).

**Errors**: those of [`httpFetch`](/http/#httpfetch), except the one about a body larger than `maxBody`.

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

The example uses [`textResponse`](/http/#textresponse), [`headerValue`](/http/#headervalue) and [`matchPath`](/http/#matchpath) with the fields of [`HttpRequest`](/http/#httprequest).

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

[`HttpResponse`](/http/#httpresponse) is a [struct](/structs/), so you can build one yourself, as here.

## Files

There are two ways to send files. [`fileResponse`](/http/#fileresponse) serves a whole folder; [`replyFile`](/http/#httpexchangereplyfile) sends one file in pieces.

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

[`mimeType`](/http/#mimetype) is what `fileResponse` and `replyFile` use to choose the content type.

## Forms

A browser sends a simple form as `application/x-www-form-urlencoded`. Two methods of a request decode it: [`formPairs`](/http/#httprequestformpairs) reads the body and [`queryPairs`](/http/#httprequestquerypairs) the part of the address after `?`.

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

[`cookies`](/http/#cookies-function) reads them, and [`setCookie`](/http/#setcookie) builds the header with the attributes of [`CookieOptions`](/http/#cookieoptions).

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

A form with a file field sends `multipart/form-data`. [`parseMultipart`](/http/#parsemultipart) splits it into [`FormPart`](/http/#formpart) values.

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

[`start`](/http/#httpexchangestart) sends the status and headers at once and returns an [`HttpBody`](/http/#httpbody). Then [`write`](/http/#httpbodywrite) sends a piece and [`close`](/http/#httpbodyclose) ends it. This suits live updates.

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

`httpListen` has sensible limits. To change them, give an [`HttpServerOptions`](/http/#httpserveroptions). This example lowers `maxBody` and reads the body in pieces.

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

Some protocols, such as WebSocket, start as an HTTP request and then use the connection for their own messages. [`upgrade`](/http/#httpexchangeupgrade) answers `101 Switching Protocols` and returns a [`net`](/net/) `Connection`. The library provides only the connection, not WebSocket itself.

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

[`httpGet`](/http/#httpget) gets an address, [`httpFetch`](/http/#httpfetch) sends any request described by an [`HttpFetch`](/http/#httpfetch-struct), and [`httpOpen`](/http/#httpopen) gives an [`HttpIncoming`](/http/#httpincoming) whose body you read in pieces, for large downloads. The `httpOpen` example is in "A response in pieces" above.

A status such as 404 is not an error; look at `response.status`.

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
    attempt("ftp://example.com/");
    attempt("127.0.0.1:8080");
    attempt("http://127.0.0.1:1/");
    return 0;
}
```

```text output
httpFetch "ftp://example.com/": only http:// and https:// addresses can be fetched, not ftp://
httpFetch "127.0.0.1:8080": parseUrl: expected `scheme://` at the start of "127.0.0.1:8080"
httpFetch "http://127.0.0.1:1/": Connection refused
```

The server functions return errors in the same way: `httpListen` when the port is taken, `reply` when a header is not allowed or the client has gone.

## HTTPS

*New in 2.0.1.*

With plain `http://`, everyone between your program and the server can read and change what is sent. With `https://` the connection is encrypted with **TLS**, and the server proves who it is with a **certificate**: a file signed by an organisation that your computer already trusts.

You need to change nothing but the address:

```saqut fragment
import { httpGet, HttpResponse } from "http";

int main() {
    let response : HttpResponse = httpGet("https://example.com/") catch e {
        print(e.message);
        return 1;
    };
    print(response.status);
    return 0;
}
```

saQut **always** checks the certificate: that it is signed by someone you trust, is not out of date, and is made for the name (or address) in your URL. There is no switch that turns this off. A check that fails is an error, such as `the server's certificate is not accepted: certificate has expired`.

### A server with a certificate of its own

A test server in your company may have a certificate that no one else trusts. Do not look for a way to skip the check: give the certificate (or the one that signed it) in PEM form, the text form that starts with `-----BEGIN CERTIFICATE-----`. You read the file yourself.

```saqut fragment
let company : byte[] = readFile("company.pem")?;
let fetch : HttpFetch = {url = "https://build.local/", certificates = company};
let response : HttpResponse = httpFetch(fetch)?;
```

These certificates are trusted **besides** the ones of your computer, for this request only.

### What it needs

The encryption is done by **OpenSSL** 3 or newer (`libssl` and `libcrypto`), which almost every Linux computer has. The saQut download also contains a copy that `saqut run` uses when the computer has none. A program made with `saqut build` needs the two libraries on the computer that runs it, or beside the program; `build` says so. Without them, `https://` requests and an HTTPS `httpListen` give an error and everything else works. `build` also names them for a server that calls `httpListen` with options, because those options can hold a certificate.

The list of trusted organisations is the one of your computer. You can replace it with the environment variables `SSL_CERT_FILE` (a PEM file) and `SSL_CERT_DIR` (a folder made with `openssl rehash`).

### Things to know

- `timeout` covers connecting, the TLS handshake and the response.
- Each `https://` request opens a new connection. Many small requests to one server are slower than over `http://`.
- TLS 1.2 is the oldest version accepted.
- A connection that is cut in the middle is an error, so you never get half a file as if it were the whole one.

### A server over HTTPS

*New in 2.0.1.*

A server needs a **certificate** and the **private key** that belongs to it. For a site on the internet you get them from a certificate authority such as Let's Encrypt. For trying things on your own computer, make a test certificate with the `openssl` command:

```sh
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes \
    -keyout key.pem -out cert.pem -days 30 -subj "/CN=localhost" \
    -addext "subjectAltName=DNS:localhost,IP:127.0.0.1"
```

The program reads the two files and gives their **content** to `httpListen`. Everything after that is the same as with plain HTTP:

```saqut fragment
import { httpListen, textResponse, HttpServer, HttpServerOptions, HttpExchange } from "http";
import { readFile } from "fs";

Result<void> serve() {
    let certificate : byte[] = readFile("cert.pem")?;
    let key : byte[] = readFile("key.pem")?;
    let options : HttpServerOptions = {certificate = certificate, key = key};
    let server : HttpServer = httpListen("127.0.0.1", 8443, options)?;
    while (true) {
        let next : opt<HttpExchange> = server.accept()?;
        let exchange : HttpExchange = next else {
            break;
        };
        exchange.reply(textResponse(200, "hello\n"))?;
    }
    return;
}

int main() {
    serve() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

Your browser does not know a test certificate and warns about it. `curl --cacert cert.pem https://localhost:8443/` trusts it for one request.

`httpListen` returns an error at once when only one of the two is given, a text is not PEM, the key has a password, or the key does not belong to the certificate. The key is never part of an error message.

Things to know about an HTTPS server:

- TLS 1.2 is the oldest version accepted, and the protocol spoken is HTTP/1.1.
- A client that speaks plain HTTP, or whose handshake fails, is disconnected. Your program hears nothing of it.
- The handshake counts toward `requestTimeout`, and the connection toward `maxConnections`.
- A certificate runs out. Give the running server the new one with [`setCertificate`](#a-new-certificate).

#### A new certificate

*New in 2.0.1.*

Gives a running HTTPS server another certificate and key, in the same PEM form as in the options. Connections made from now on get the new one. Connections that are already open go on with the one they began with.

```saqut fragment
let certificate : byte[] = readFile("cert.pem")?;
let key : byte[] = readFile("key.pem")?;
server.setCertificate(certificate, key)?;
```

It returns an error, and the server keeps the certificate it had, when the texts cannot be used or the key does not fit. It is also an error for a plain HTTP server and for a closed one. Any thread may call it.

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
