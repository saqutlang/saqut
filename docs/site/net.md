---
title: "net"
description: "Open TCP connections and listen for them."
tableOfContents:
  maxHeadingLevel: 4
---

**TCP** is the way two programs send a stream of bytes to each other over a network. One side **listens** on a numbered **port**; the other **connects** to it. After that both can write and read. The `net` module does this. For web pages use [`http`](/http/), which is built for that protocol.

## Quick answers

| I want to… | Use |
|---|---|
| wait for connections | [`tcpListen`](/net/#tcplisten), [`Listener.accept`](/net/#listeneraccept) |
| connect to a server | [`tcpConnect`](/net/#tcpconnect) |
| send and receive bytes | [`Connection.write`](/net/#connectionwrite), [`Connection.read`](/net/#connectionread) |
| not wait forever | [`Connection.setTimeout`](/net/#connectionsettimeout) |
| find the address of a name | [`lookup`](/net/#lookup) |

## First example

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
- `close()` closes the connection. Whoever opens it closes it. If a thread dies of a panic, the connections and listeners it owns are closed for you; a thread that ends normally closes nothing. [`defer connection.close();`](/errors/#cleaning-up-defer) closes it however the block ends (new in 2.0.1). See [what stops when](/what-stops-when/).

## Reference

Every name the `net` module exports. Methods need no import.

**Error types**: an entry names the `type` of its [error](/errors/). "The system's reason" means the type follows what the operating system reports (`NotFound`, `AlreadyExists`, `PermissionDenied`, `InvalidArgument`, `Closed`, `ConnectionFailed`, `TimedOut`, `LimitReached`, `Unsupported` or `Other`), and `e.code` holds its name, such as `"ENOENT"`.

### tcpListen

```saqut signature
Result<Listener> tcpListen(
    address : string,
    port : int
)
```

Listens for TCP connections.

**Parameters**

- **address** (`string`): a numeric address: `"127.0.0.1"` (this computer only), `"0.0.0.0"` (all IPv4) or `"::"` (all IPv4 and IPv6). Names are not looked up
- **port** (`int`): 0 to 65535; with `0` the system picks a free one

**Returns**: a [`Listener`](/net/#listener).

**Errors**

- The address is not numeric or the port is out of range.
- The system refuses, for example because the port is in use.

**Error type**: `InvalidArgument` for a bad address, port or option, `NotFound` for a name with no address; otherwise the system's reason.

### tcpConnect

```saqut signature
Result<Connection> tcpConnect(
    host : string,
    port : int,
    timeout : int
)
```

Connects to another program. The addresses of a name are tried in turn.

**Parameters**

- **host** (`string`): a host name or a numeric address
- **port** (`int`): 1 to 65535
- **timeout** (`int`): the most milliseconds for the lookup and all attempts together, at least 1

**Returns**: a [`Connection`](/net/#connection).

**Errors**

- The host, the port or the timeout is not valid, or the name has no address.
- Nobody listens there (connection refused), or the time is over.

**Error type**: `InvalidArgument` for a bad address, port or option, `NotFound` for a name with no address; otherwise the system's reason.

### Listener

```saqut signature
struct Listener {
    id : long;
    port : int;
}
```

A listening socket, made by [`tcpListen`](/net/#tcplisten).

**Fields**

- **id** (`long`): the number the library uses for the listener; do not change it
- **port** (`int`): the port it really listens on

#### Listener.accept

```saqut signature
Result<opt<Connection>> accept()
```

Waits for the next client.

**Returns**: a [`Connection`](/net/#connection), or `null` once the listener is closed.

**Errors**: The system cannot take the connection.

**Error type**: The system's reason.

#### Listener.close

```saqut signature
void close()
```

Stops listening. A waiting `accept` gives `null`. Open connections go on.

### Connection

```saqut signature
struct Connection {
    id : long;
    remoteAddress : string;
    remotePort : int;
}
```

One TCP connection, made by [`tcpConnect`](/net/#tcpconnect) or [`Listener.accept`](/net/#listeneraccept). Close it when you are done.

**Fields**

- **id** (`long`): the number the library uses for the connection; do not change it
- **remoteAddress** (`string`): the numeric address of the other side
- **remotePort** (`int`): the port of the other side

#### Connection.read

```saqut signature
Result<byte[]> read(max : int)
```

Waits for at least one byte and reads what has arrived.

**Parameters**

- **max** (`int`): the largest number of bytes to return, at least 1

**Returns**: the bytes; an empty array when the other side has finished.

**Errors**

- The value of `max` is below 1, or the timeout is negative.
- The time set with [`Connection.setTimeout`](/net/#connectionsettimeout) is over. The connection stays open.
- The connection is closed or has broken.

**Error type**: `TimedOut` when the time is over, `Closed` for a closed connection; otherwise the system's reason.

#### Connection.write

```saqut signature
Result<void> write(data : byte[])
```

Writes all of the data and waits while the other side does not take it. Two writes at the same time take turns.

**Parameters**

- **data** (`byte[]`): the bytes to send

**Errors**: The connection is closed or breaks, or the time is over. After such an error the connection is closed, because it is unknown how much went out.

**Error type**: `TimedOut` when the time is over, `Closed` for a closed connection; otherwise the system's reason.

#### Connection.setTimeout

```saqut signature
void setTimeout(milliseconds : int)
```

Sets the longest wait of a later `read` or `write` without any progress.

**Parameters**

- **milliseconds** (`int`): the limit; `0`, the default, waits for ever. A negative value makes `read` and `write` fail

#### Connection.close

```saqut signature
void close()
```

Closes the connection. A thread that waits in `read` or `write` wakes with an error. Closing again does nothing.

#### Connection.localAddress

```saqut signature
Result<string> localAddress()
```

Asks the address on your side.

**Returns**: the numeric address of this end of the connection.

**Errors**: The connection is closed.

**Error type**: `Closed`.

### lookup

```saqut signature
Result<string[]> lookup(name : string)
```

Finds the numeric addresses of a host name. It waits at most 30 seconds.

**Parameters**

- **name** (`string`): a host name; a numeric address gives itself

**Returns**: the addresses, in the order of the system, without repeats.

**Errors**: The name is not valid or has no address, or the time is over.

**Error type**: `NotFound` for a name with no address, `TimedOut` when the time is over; otherwise the system's reason.

## Members

In the reference: [`tcpListen`](/net/#tcplisten), [`tcpConnect`](/net/#tcpconnect), [`Listener.accept`](/net/#listeneraccept), [`Connection.read`](/net/#connectionread), [`Connection.write`](/net/#connectionwrite), [`Connection.setTimeout`](/net/#connectionsettimeout), [`Connection.close`](/net/#connectionclose), [`Listener.close`](/net/#listenerclose), [`Connection.localAddress`](/net/#connectionlocaladdress), [`lookup`](/net/#lookup).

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
import { tcpListen, tcpConnect, lookup } from "net";

int main() {
    tcpConnect("127.0.0.1", 1, 1000) catch e {
        print(e.message);
    };
    tcpListen("localhost", 8080) catch e {
        print(e.message);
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
