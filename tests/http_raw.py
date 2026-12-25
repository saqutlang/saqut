"""A server process and a raw client, shared by http_stream.py and http_files.py."""
import os
import select
import socket
import subprocess
import time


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
