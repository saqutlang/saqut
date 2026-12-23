"""A minimal LSP client over the stdin/stdout of a real `saqut lsp` process."""
import json
import os
import queue
import subprocess
import tempfile
import threading
import time
import urllib.parse


def uri_of(path):
    return "file://" + urllib.parse.quote(str(path))


class Server:
    def __init__(self, binary, initialize=True, params=None):
        self.stderr = tempfile.TemporaryFile()
        self.process = subprocess.Popen([binary, "lsp"], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=self.stderr)
        self.inbox = queue.Queue()
        self.published = {}  # uri -> the latest publishDiagnostics params
        self.log = []        # every publishDiagnostics params, in order
        self.next_id = 0
        threading.Thread(target=self._read, daemon=True).start()
        if initialize:
            self.capabilities = self.request("initialize", dict({"capabilities": {}}, **(params or {})))["result"]["capabilities"]
            self.notify("initialized", {})

    def _read(self):
        stream = self.process.stdout
        while True:
            length = None
            while True:
                line = stream.readline()
                if not line:
                    self.inbox.put(None)
                    return
                if line == b"\r\n":
                    break
                name, _, value = line.decode("ascii").partition(":")
                assert name == "Content-Length", "junk on stdout: %r" % line
                length = int(value)
            self.inbox.put(json.loads(stream.read(length).decode("utf-8")))

    def send_bytes(self, data):
        self.process.stdin.write(data)
        self.process.stdin.flush()

    def send_body(self, body):
        self.send_bytes(b"Content-Length: %d\r\n\r\n" % len(body) + body)

    def send(self, message):
        self.send_body(json.dumps(message).encode("utf-8"))

    def notify(self, method, params=None):
        self.send({"jsonrpc": "2.0", "method": method, "params": params or {}})

    def start_request(self, method, params=None):
        self.next_id += 1
        self.send({"jsonrpc": "2.0", "id": self.next_id, "method": method, "params": params or {}})
        return self.next_id

    def _take(self, timeout):
        try:
            message = self.inbox.get(timeout=timeout)
        except queue.Empty:
            return None
        if message is None:
            raise AssertionError("the server ended (code %s): %s"
                                 % (self.process.poll(), self.errors()))
        if message.get("method") == "textDocument/publishDiagnostics":
            params = message["params"]
            self.published[params["uri"]] = params
            self.log.append(params)
        return message

    def response(self, request_id, timeout=20):
        end = time.time() + timeout
        while time.time() < end:
            message = self._take(end - time.time())
            if message and message.get("id") == request_id and "method" not in message:
                return message
        raise AssertionError("no response to %d: %s" % (request_id, self.errors()))

    def request(self, method, params=None):
        return self.response(self.start_request(method, params))

    def wait_for(self, uri, predicate, timeout=20):
        """Waits until the latest diagnostics of `uri` satisfy `predicate`; returns them."""
        end = time.time() + timeout
        while True:
            if uri in self.published and predicate(self.published[uri]):
                return self.published[uri]["diagnostics"]
            if time.time() >= end:
                raise AssertionError("diagnostics of %s: %s; %s"
                                     % (uri, self.published.get(uri), self.errors()))
            self._take(end - time.time())

    def drain(self, seconds=0.5):
        end = time.time() + seconds
        while time.time() < end:
            self._take(max(0.01, end - time.time()))

    def open(self, uri, text, version=1):
        self.notify("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "saqut", "version": version, "text": text}})

    def change(self, uri, version, *changes):
        changes = [c if isinstance(c, dict) else {"text": c} for c in changes]
        self.notify("textDocument/didChange", {
            "textDocument": {"uri": uri, "version": version}, "contentChanges": changes})

    def alive(self):
        """The server still answers."""
        reply = self.request("saqut/standardSource", {"uri": "saqut-std:/array.sqt"})
        assert "text" in reply["result"], reply
        assert self.process.poll() is None, self.errors()

    def errors(self):
        self.stderr.seek(0)
        return self.stderr.read()[-3000:].decode("utf-8", "replace")

    def rss_kilobytes(self):
        with open("/proc/%d/status" % self.process.pid) as status:
            for line in status:
                if line.startswith("VmRSS:"):
                    return int(line.split()[1])

    def stop(self):
        """shutdown + exit; returns the exit code."""
        assert self.request("shutdown")["result"] is None
        self.notify("exit")
        return self.process.wait(timeout=20)

    def kill(self):
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait()


def edit(line, character, end_line, end_character, text):
    return {"range": {"start": {"line": line, "character": character},
                      "end": {"line": end_line, "character": end_character}}, "text": text}
