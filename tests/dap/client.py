"""A minimal DAP client over the stdin/stdout of a real `saqut dap` process."""
import json
import os
import queue
import subprocess
import tempfile
import threading
import time


class Adapter:
    def __init__(self, binary, initialize=True, **arguments):
        self.stderr = tempfile.TemporaryFile()
        self.process = subprocess.Popen([binary, "dap"], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=self.stderr)
        self.inbox = queue.Queue()
        self.events = []    # received, not yet consumed by event()
        self.output = {"stdout": "", "stderr": ""}
        self.history = []   # every message, in order
        self.seq = 0
        threading.Thread(target=self._read, daemon=True).start()
        if initialize:
            self.capabilities = self.ok("initialize", dict(adapterID="saqut", **arguments))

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
                name, _, value = line.decode("ascii", "replace").partition(":")
                if name != "Content-Length":
                    self.inbox.put({"type": "junk", "line": repr(line)})
                    return
                length = int(value)
            self.inbox.put(json.loads(stream.read(length).decode("utf-8")))

    def errors(self):
        self.stderr.seek(0)
        return self.stderr.read().decode("utf-8", "replace")

    def send_body(self, body):
        self.process.stdin.write(b"Content-Length: %d\r\n\r\n" % len(body) + body)
        self.process.stdin.flush()

    def send(self, command, arguments=None):
        self.seq += 1
        message = {"seq": self.seq, "type": "request", "command": command}
        if arguments is not None:
            message["arguments"] = arguments
        self.send_body(json.dumps(message).encode("utf-8"))
        return self.seq

    def _take(self, end):
        try:
            message = self.inbox.get(timeout=max(end - time.time(), 0.01))
        except queue.Empty:
            raise AssertionError("timeout: %s %s" % (self.history[-5:], self.errors()))
        if message is None:
            raise AssertionError("the adapter ended (%s): %s" % (self.process.poll(), self.errors()))
        assert message["type"] != "junk", "junk on stdout: %s" % message["line"]
        self.history.append(message)
        if message.get("event") == "output":
            body = message["body"]
            self.output[body["category"]] += body["output"]
        elif message["type"] == "event":
            self.events.append(message)
        return message

    def response(self, request, timeout=30):
        end = time.time() + timeout
        while True:
            message = self._take(end)
            if message["type"] == "response" and message["request_seq"] == request:
                return message

    def request(self, command, arguments=None):
        return self.response(self.send(command, arguments))

    def ok(self, command, arguments=None):
        response = self.request(command, arguments)
        assert response["success"], "%s failed: %s" % (command, response.get("message"))
        return response.get("body", {})

    def fails(self, command, arguments=None):
        response = self.request(command, arguments)
        assert not response["success"], "%s succeeded: %s" % (command, response)
        return response["message"]

    def event(self, name, timeout=30):
        end = time.time() + timeout
        while True:
            for i, event in enumerate(self.events):
                if event["event"] == name:
                    del self.events[i]
                    return event["body"]
            self._take(end)

    def children(self):
        """The process ids of the adapter's child processes."""
        result = []
        tasks = "/proc/%d/task" % self.process.pid
        for task in os.listdir(tasks):
            try:
                with open("%s/%s/children" % (tasks, task)) as file:
                    result += [int(pid) for pid in file.read().split()]
            except FileNotFoundError:
                pass
        return result

    def close(self):
        """Closes stdin and waits; the adapter must end by itself."""
        if not self.process.stdin.closed:
            self.process.stdin.close()
        code = self.process.wait(timeout=30)
        self.process.stdout.close()
        return code

    def kill(self):
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait()
