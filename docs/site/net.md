---
title: "net"
description: "Open TCP connections and listen for them."
---

**TCP** is the way two programs send a stream of bytes to each other over a network. One side **listens** on a numbered **port**; the other **connects** to it. After that both can write and read. The `net` module does this. For web pages use [`http`](/http/), which is built for that protocol.

This program is a server that sends back what it receives (an *echo* server), and a client, in one file:

```saqut title="echo.sqt"
import { tcpListen, tcpConnect, Listener, Connection } from "net";

void talk(connection : Connection) {
    while (true) {
        let data : byte[] = connection.read(1024) catch e {
            print(e.message);
            break;
        };
        if (data.isEmpty()) {
            break;
        }
        connection.write(data) catch e {
            print(e.message);
            break;
        };
    }
    connection.close();
}

void serve(server : Listener) {
    while (true) {
        let connection : Connection = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        spawn talk(connection);
    }
}

Result<void> run() {
    let server : Listener = tcpListen("127.0.0.1", 0)?;
    spawn serve(copy server);

    let client : Connection = tcpConnect("127.0.0.1", server.port, 5000)?;
    client.write("hello" as byte[])?;
    let answer : byte[] = client.read(1024)?;
    print(answer as string);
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
hello
```

## Line by line

- `tcpListen("127.0.0.1", 0)` listens on this computer only. Port `0` lets the system pick a free port, and `server.port` says which.
- `server.accept()` waits for a client. It gives `null` once the listener is closed, which ends the loop.
- `spawn talk(connection)` handles each client in its own [thread](/threads/), so one slow client does not hold up the others.
- `tcpConnect(host, port, timeout)` connects. The timeout is in milliseconds.
- `read(max)` waits for at least one byte and gives at most `max`. An empty array means the other side has finished.
- `write(data)` writes all of the data.
- `close()` closes the connection. Whoever opens it closes it. If a thread dies of a panic, the connections and listeners it owns are closed for you; a thread that ends normally closes nothing. See [what stops when](/what-stops-when/).

## Members

- `Result<Listener> tcpListen(address : string, port : int)`<br />the address is a number: `"127.0.0.1"`, `"0.0.0.0"` (all IPv4) or `"::"` (all IPv4 and IPv6); names are not looked up
- `Result<Connection> tcpConnect(host : string, port : int, timeout : int)`<br />a name or an address; the timeout covers the lookup and all attempts, at least 1
- `Result<opt<Connection>> accept()` on a `Listener`<br />`null` once the listener is closed
- `Result<byte[]> read(max : int)`, `Result<void> write(data : byte[])`
- `void setTimeout(milliseconds : int)`<br />the longest wait of a later `read` or `write`; `0` (the default) waits for ever
- `void close()` on a `Connection` or a `Listener`
- `Result<string> localAddress()`<br />the address of this end
- `Result<string[]> lookup(name : string)`<br />the numeric addresses of a host name; waits at most 30 seconds

A `Connection` is a [struct](/structs/) with `id`, `remoteAddress` and `remotePort`. A `Listener` has `id` and `port`.

Bytes can arrive in pieces that do not match the writes. If your messages have a shape, for example lines, collect the pieces until you have a whole one.

## The end of a connection

When the other side closes, `read` gives an empty array. After your listener is closed, `accept` gives `null`.

```saqut title="end.sqt"
import { tcpListen, tcpConnect, Listener, Connection } from "net";

Result<void> run() {
    let server : Listener = tcpListen("127.0.0.1", 0)?;
    let client : Connection = tcpConnect("127.0.0.1", server.port, 5000)?;
    let accepted : Connection = server.accept()? else {
        return;
    };

    client.write("bye" as byte[])?;
    client.close();

    while (true) {
        let data : byte[] = accepted.read(2)?;
        if (data.isEmpty()) {
            print("the other side has finished");
            break;
        }
        print(data as string);
    }
    accepted.close();
    server.close();
    print(server.accept()? == null);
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
by
e
the other side has finished
true
```

## Timeouts

A read without a timeout can wait for ever. A read that runs out of time gives an error and leaves the connection open. Closing twice does nothing; writing to a closed connection is an error. Closing a connection also wakes threads that wait on it, with an error.

```saqut title="timeout.sqt"
import { tcpListen, tcpConnect, Listener, Connection } from "net";

Result<void> run() {
    let server : Listener = tcpListen("127.0.0.1", 0)?;
    let client : Connection = tcpConnect("127.0.0.1", server.port, 5000)?;

    client.setTimeout(200);
    let data : byte[] = client.read(100) catch e {
        print(e.message);
        yield [];
    };
    print("still open, read " + data.length.toString() + " bytes");

    client.close();
    client.close();
    client.write("late" as byte[]) catch e {
        print(e.message);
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
read: timed out
still open, read 0 bytes
write: the connection is closed
```

## Addresses

```saqut title="address.sqt"
import { tcpListen, tcpConnect, lookup, Listener, Connection } from "net";

Result<void> run() {
    let server : Listener = tcpListen("127.0.0.1", 0)?;
    let client : Connection = tcpConnect("localhost", server.port, 5000)?;
    let accepted : Connection = server.accept()? else {
        return;
    };

    print(client.remoteAddress);
    print(client.localAddress()?);
    print(accepted.remoteAddress);
    print(client.remotePort == server.port);
    print(accepted.remotePort > 0);
    print(lookup("127.0.0.1")?);
    print(lookup("localhost")?.contains("127.0.0.1"));

    accepted.close();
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
127.0.0.1
127.0.0.1
127.0.0.1
true
true
["127.0.0.1"]
true
```

`lookup` gives the addresses in the order of the system, without repeats. A name can have several.

`saqut run --debug` reports connections that were not closed.

## Common mistake

Giving a name to `tcpListen`, or connecting to a port where nobody listens:

```saqut title="neterrors.sqt"
import { tcpListen, tcpConnect, lookup, Listener, Connection } from "net";

int main() {
    let connection : Connection = tcpConnect("127.0.0.1", 1, 1000) catch e {
        print(e.message);
        yield {id = 0, remoteAddress = "", remotePort = 0};
    };
    let server : Listener = tcpListen("localhost", 8080) catch e {
        print(e.message);
        yield {id = 0, port = 0};
    };
    return 0;
}
```

```text output
tcpConnect "127.0.0.1": Connection refused
tcpListen "localhost": not a numeric IP address
```

## Exercise

Write a server that answers each client with its own message in capital letters.

<details>
<summary>Answer</summary>

```saqut title="upper.sqt"
import { tcpListen, tcpConnect, Listener, Connection } from "net";

void talk(connection : Connection) {
    while (true) {
        let data : byte[] = connection.read(1024) catch e {
            print(e.message);
            break;
        };
        if (data.isEmpty()) {
            break;
        }
        connection.write((data as string).toUpper() as byte[]) catch e {
            print(e.message);
            break;
        };
    }
    connection.close();
}

void serve(server : Listener) {
    while (true) {
        let connection : Connection = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        spawn talk(connection);
    }
}

Result<void> run() {
    let server : Listener = tcpListen("127.0.0.1", 0)?;
    spawn serve(copy server);

    let client : Connection = tcpConnect("127.0.0.1", server.port, 5000)?;
    client.write("hello" as byte[])?;
    let answer : byte[] = client.read(1024)?;
    print(answer as string);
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
HELLO
```

</details>

Next: [url](/url/).
