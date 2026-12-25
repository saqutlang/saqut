#!/usr/bin/env python3
"""End to end tests of `saqut lsp`. usage: python3 test_lsp.py <path-to-saqut> [unittest args]"""
import glob
import os
import pathlib
import subprocess
import sys
import tempfile
import time
import unittest
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from client import Server, edit, uri_of  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[2]
SAQUT = None

GOOD = "int main() { return 0; }\n"
BAD = "int main() { return nothing; }\n"


def none(params):
    return not params["diagnostics"]


def some(params):
    return bool(params["diagnostics"])


def no_missing_import_name(params):
    # an open library is its own entry; whether it then needs no `main` is the checker's business
    return all(d["code"] == "MissingMain" for d in params["diagnostics"])


def at_version(version, predicate):
    return lambda params: params.get("version") == version and predicate(params)


class LspTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="saqut lsp ığ ")
        self.addCleanup(self.directory.cleanup)
        self.root = pathlib.Path(self.directory.name).resolve()
        self.server = Server(SAQUT)
        self.addCleanup(self.server.kill)

    def path(self, name, text=None):
        path = self.root / name
        if text is not None:
            path.write_bytes(text if isinstance(text, bytes) else text.encode("utf-8"))
        return path

    def open(self, name, text, on_disk=True):
        path = self.path(name, text if on_disk else None)
        self.server.open(uri_of(path), text)
        return uri_of(path)

    def test_capabilities(self):
        capabilities = self.server.capabilities
        for name in ("definitionProvider", "hoverProvider", "referencesProvider",
                     "documentSymbolProvider", "completionProvider"):
            self.assertTrue(capabilities[name])
        self.assertEqual(capabilities["textDocumentSync"]["change"], 2)

    def test_error_is_reported_and_cleared(self):
        uri = self.open("a.sqt", BAD)
        found = self.server.wait_for(uri, some)
        self.assertEqual(found[0]["severity"], 1)
        self.assertEqual(found[0]["source"], "saqut")
        self.assertIn("nothing", found[0]["message"])
        self.assertEqual(found[0]["range"]["start"], {"line": 0, "character": 20})
        self.server.change(uri, 2, GOOD)
        self.server.wait_for(uri, at_version(2, none))
        self.assertEqual(self.server.stop(), 0)

    def test_ignored_result_is_a_warning_with_utf16_range(self):
        text = ('Result<void> work(text : string) { return; }\n'
                'void main() { let s : string = "\U0001F600\u0131"; work(s); }\n')
        uri = self.open("a.sqt", text)
        found = self.server.wait_for(uri, some)
        self.assertEqual(len(found), 1)
        self.assertEqual(found[0]["severity"], 2)
        self.assertEqual(found[0]["code"], "IgnoredResult")
        self.assertIn("work(...) catch e", found[0]["message"])
        line = text.split("\n")[1]
        start = len(line[:line.index("work(s)")].encode("utf-16-le")) // 2
        self.assertEqual(found[0]["range"], {"start": {"line": 1, "character": start},
                                             "end": {"line": 1, "character": start + 7}})

    def test_an_error_after_many_warnings_is_published(self):
        text = "int main() {\n" + ";;\n" * 110 + 'let a : int = "x";\nreturn a; }\n'
        uri = self.open("a.sqt", text)
        found = self.server.wait_for(uri, some)
        errors = [d for d in found if d["severity"] == 1]
        self.assertEqual(len(errors), 1)
        self.assertEqual(errors[0]["range"]["start"]["line"], 111)
        self.assertEqual(len(found), 100)

    def test_incremental_change(self):
        uri = self.open("a.sqt", GOOD)
        self.server.wait_for(uri, none)
        self.server.change(uri, 2, edit(0, 20, 0, 21, "nothing"))
        self.server.wait_for(uri, at_version(2, some))
        self.server.change(uri, 3, edit(0, 20, 0, 27, "0"))
        self.server.wait_for(uri, at_version(3, none))

    def test_utf16_columns_and_crlf(self):
        text = 'int main() {\r\n    let s : string = "ı😀"; nothing();\r\n    return 0;\r\n}\r\n'
        uri = self.open("u.sqt", text)
        found = self.server.wait_for(uri, some)
        line = text.split("\r\n")[1]
        column = len(line[:line.index("nothing")].encode("utf-16-le")) // 2
        self.assertEqual(found[0]["range"]["start"], {"line": 1, "character": column})
        # an edit given in UTF-16 columns, after the astral character, and one across lines
        self.server.change(uri, 2, edit(1, column, 1, column + len("nothing();"), ""))
        self.server.wait_for(uri, at_version(2, none))
        self.server.change(uri, 3, edit(1, column, 2, 4, "\r\n    nothing();\r\n    "))
        found = self.server.wait_for(uri, at_version(3, some))
        self.assertEqual(found[0]["range"]["start"], {"line": 2, "character": 4})

    def test_unsaved_import_and_its_diagnostics(self):
        library = self.path("lib ö.sqt", "export int one() { return 1; }\n")
        main = 'import { one } from "lib ö.sqt";\nint main() { return one(); }\n'
        main_uri = self.open("main.sqt", main)
        self.server.wait_for(main_uri, none)
        # the import is open and has an unsaved error: reported for it, while the disk is fine
        library_uri = uri_of(library)
        self.server.open(library_uri, "export int one() { return missing; }\n")
        self.server.wait_for(library_uri, some)
        self.server.change(library_uri, 2, "export int two() { return 2; }\n")
        self.server.wait_for(main_uri, some)  # the importer is checked again
        self.server.wait_for(library_uri, no_missing_import_name)
        self.server.change(library_uri, 3, "export int one() { return 1; }\n")
        self.server.wait_for(main_uri, none)

    def test_diagnostics_of_a_closed_import_are_removed(self):
        library = self.path("lib.sqt", "export int one() { return missing; }\n")
        main_uri = self.open("main.sqt",
                             'import { one } from "lib.sqt";\nint main() { return one(); }\n')
        self.server.wait_for(uri_of(library), some)
        self.server.change(main_uri, 2, GOOD)
        self.server.wait_for(uri_of(library), none)

    def test_missing_import_appears(self):
        main_uri = self.open("main.sqt",
                             'import { one } from "later.sqt";\nint main() { return one(); }\n')
        self.server.wait_for(main_uri, some)
        self.open("later.sqt", "export int one() { return 1; }\n")
        self.server.wait_for(main_uri, none)

    def test_close_clears(self):
        uri = self.open("a.sqt", BAD)
        self.server.wait_for(uri, some)
        self.server.notify("textDocument/didClose", {"textDocument": {"uri": uri}})
        self.server.wait_for(uri, none)

    def test_200_quick_edits(self):
        uri = self.open("a.sqt", GOOD)
        self.server.wait_for(uri, none)
        before = len(self.server.log)
        for version in range(2, 202):
            self.server.change(uri, version, BAD if version % 2 == 0 else GOOD)
        self.server.wait_for(uri, at_version(201, none))
        self.assertLess(len(self.server.log) - before, 20, "edits are not coalesced")

    def test_memory_after_500_edits(self):
        uri = self.open("a.sqt", GOOD)
        self.server.wait_for(uri, none)

        def rounds(first, count):
            for version in range(first, first + count):
                self.server.change(uri, version, "// %d\n" % version + BAD)
                self.server.request("textDocument/documentSymbol", {"textDocument": {"uri": uri}})

        rounds(2, 100)
        before = self.server.rss_kilobytes()
        rounds(102, 400)
        after = self.server.rss_kilobytes()
        print("\n  rss after 100 checks %d kB, after 500 checks %d kB" % (before, after))
        self.assertLess(after - before, 20000)

    def test_queries_answer(self):
        uri = self.open("a.sqt", GOOD)
        position = {"textDocument": {"uri": uri}, "position": {"line": 0, "character": 5}}
        for method in ("definition", "hover", "references", "documentSymbol", "completion"):
            reply = self.server.request("textDocument/" + method, position)
            self.assertIn("result", reply)

    def test_standard_source(self):
        reply = self.server.request("saqut/standardSource", {"uri": "saqut-std:/array.sqt"})
        self.assertEqual(reply["result"]["text"], (ROOT / "std/array.sqt").read_text("utf-8"))
        reply = self.server.request("saqut/standardSource", {"uri": "saqut-std:/nope.sqt"})
        self.assertIsNone(reply["result"])

    def test_unknown_request_and_cancel(self):
        self.assertEqual(self.server.request("textDocument/rename")["error"]["code"], -32601)
        self.server.notify("$/unknownNotification")
        self.open("a.sqt", GOOD)
        # the cancellation is noted before the request's turn comes
        self.server.notify("$/cancelRequest", {"id": self.server.next_id + 1})
        reply = self.server.request("textDocument/hover", {})
        self.assertEqual(reply["error"]["code"], -32800)

    def test_broken_messages(self):
        uri = self.open("a.sqt", GOOD)
        self.server.send_body(b"{ not json")
        self.server.send_body(b'{"jsonrpc":"2.0","method":"x","params":"\xff\xc4"}')
        self.server.send_body(b"[" * 2000000)
        self.server.send_body(b"")
        self.server.send_body(b"[1,2]")
        self.server.send({"jsonrpc": "2.0", "method": 5, "id": 90})
        for method in ("didOpen", "didChange", "didClose"):
            for params in ({}, {"textDocument": 3}, {"textDocument": {"uri": 4}, "contentChanges": 1}):
                self.server.notify("textDocument/" + method, params)
        self.server.change(uri, 2, edit(9, 9, 0, 0, "x"), {"range": 1, "text": "y"}, {})
        self.server.change("file:///nope.sqt", 1, "x")
        for params in ({}, {"textDocument": {"uri": uri}},
                       {"textDocument": {"uri": uri}, "position": {"line": -1, "character": 10 ** 12}},
                       {"textDocument": {"uri": uri}, "position": {"line": 10 ** 9, "character": 0}}):
            self.assertIn("result", self.server.request("textDocument/hover", params))
        self.server.alive()
        self.assertEqual(self.server.stop(), 0)

    def test_empty_and_odd_files(self):
        self.server.open(uri_of(self.path("empty.sqt", "")), "")
        self.server.open("untitled:Untitled-1", BAD)
        self.server.wait_for("untitled:Untitled-1", some)
        self.open("main.sqt", 'import { a } from "half.sqt";\nint main() { return 0; }\n')
        self.path("half.sqt", "// ığ".encode("utf-8")[:-1])  # cut inside a character
        self.server.notify("workspace/didChangeWatchedFiles", {"changes": []})
        self.server.open(uri_of(self.path("nul.sqt", "\0")), "\0\ufeff\0")
        self.server.alive()

    def cut_everywhere(self, source):
        """Every prefix of `source`, 7 bytes apart, on a server of its own; how many there were."""
        server = Server(SAQUT)
        try:
            uri = uri_of(self.root / source.name)
            server.open(uri, "")
            data = source.read_bytes()
            lengths = range(0, len(data) + 7, 7)
            for version, length in enumerate(lengths, 2):
                server.change(uri, version, data[:length].decode("utf-8", "replace"))
                reply = server.request("textDocument/completion", {
                    "textDocument": {"uri": uri}, "position": {"line": 10 ** 6, "character": 0}})
                self.assertIn("result", reply, "%s cut at %d" % (source.name, length))
            return len(lengths)
        finally:
            server.kill()

    def test_truncated_programs(self):
        sources = [ROOT / "bench/tree_parse.sqt"]
        sources += [pathlib.Path(p) for p in sorted(glob.glob(str(ROOT / "tests/sqt/*.sqt")))[::37][:10]]
        sources.sort(key=lambda source: -source.stat().st_size)  # the longest one starts first
        with ThreadPoolExecutor(max_workers=4) as pool:
            counts = list(pool.map(self.cut_everywhere, sources))
        print("\n  %d truncated programs" % sum(counts))

    def test_exit_codes(self):
        self.server.notify("exit")
        self.assertEqual(self.server.process.wait(timeout=20), 1)  # no shutdown before it
        other = Server(SAQUT, initialize=False)
        self.addCleanup(other.kill)
        reply = other.request("textDocument/hover")
        self.assertEqual(reply["error"]["code"], -32002)
        other.process.stdin.close()  # the editor died
        self.assertEqual(other.process.wait(timeout=20), 1)

    def test_broken_framing_ends_the_server(self):
        self.server.send_bytes(b"Content-Length: -5\r\n\r\n{}")
        self.server.process.stdin.close()
        self.assertEqual(self.server.process.wait(timeout=20), 1)

    def test_closed_output_does_not_kill_by_signal(self):
        process = subprocess.Popen([SAQUT, "lsp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                   stderr=subprocess.DEVNULL)
        self.addCleanup(process.wait)
        self.addCleanup(process.kill)
        process.stdout.close()  # nothing can be written any more
        body = b'{"jsonrpc":"2.0","id":1,"method":"initialize","params":{}}'
        process.stdin.write(b"Content-Length: %d\r\n\r\n" % len(body) + body)
        process.stdin.flush()
        time.sleep(0.5)
        self.assertIsNone(process.poll())
        process.stdin.close()
        self.assertEqual(process.wait(timeout=20), 1)

    def complete(self, uri, line, character, trigger=None):
        context = {"triggerKind": 2, "triggerCharacter": trigger} if trigger else {"triggerKind": 1}
        result = self.server.request("textDocument/completion", {
            "textDocument": {"uri": uri}, "position": {"line": line, "character": character},
            "context": context})["result"]
        # a list that names more than it shows (`isIncomplete`) comes as an object
        return result["items"] if isinstance(result, dict) else result

    def test_completion_trigger_characters(self):
        provider = self.server.capabilities["completionProvider"]
        self.assertEqual(provider["triggerCharacters"], [".", '"', "/"])

    def test_words_kept_for_later(self):
        # DECISIONS.md K-150: a member may be called `match`; a bare name may not
        lines = ["class Text { public int match(a : int) { return a; } }", "int main() {",
                 "    let t : Text = new Text();", "    t.match(1);", "    return 0;", "}", ""]
        uri = self.open("k.sqt", "\n".join(lines))
        labels = [i["label"] for i in self.complete(uri, 3, 6, ".")]
        self.assertIn("match", labels)
        where = {"textDocument": {"uri": uri}, "position": {"line": 3, "character": 7}}
        hover = self.server.request("textDocument/hover", where)["result"]
        self.assertIn("match", str(hover))
        definition = self.server.request("textDocument/definition", where)["result"]
        self.assertIn("'line': 0", str(definition))
        offered = [i["label"] for i in self.complete(uri, 4, 4)]
        for word in ("is", "match", "union", "abstract", "constructor", "async", "await", "try",
                     "throw", "finally", "operator", "typeof", "instanceof", "macro", "defer"):
            self.assertNotIn(word, offered)

    def test_a_mutex_offers_no_members(self):
        lines = ["int main() {", "    let m : mutex<int[]> = mutex<int[]>([1]);", "    m.get();",
                 "    return 0;", "}", ""]
        uri = self.open("m.sqt", "\n".join(lines))
        self.assertEqual([i["label"] for i in self.complete(uri, 2, 6, ".")], [])
        where = {"textDocument": {"uri": uri}, "position": {"line": 2, "character": 7}}
        self.assertIsNone(self.server.request("textDocument/hover", where)["result"])

    def test_completion_of_an_import_path(self):
        (self.root / "geo").mkdir()
        self.path("geo/shapes.sqt", "export int area() { return 1; }\n")
        self.path("helper.sqt", "export int help() { return 1; }\n")
        text = 'import { area } from "geo/sh";\n'
        uri = self.open("main.sqt", text)
        start = text.index('"') + 1
        items = {i["label"]: i for i in self.complete(uri, 0, start, '"')}
        self.assertEqual(items["fs"]["kind"], 9)
        self.assertEqual(items["helper.sqt"]["kind"], 17)
        self.assertNotIn("command", items["helper.sqt"])
        folder = items["geo/"]
        self.assertEqual(folder["kind"], 19)
        self.assertEqual(folder["command"]["command"], "editor.action.triggerSuggest")
        # the `/` that follows is replaced with the directory, not doubled
        self.assertEqual(folder["textEdit"], {"newText": "geo/", "range": {
            "start": {"line": 0, "character": start},
            "end": {"line": 0, "character": start + 4}}})
        items = self.complete(uri, 0, start + 5, "/")
        self.assertEqual([i["label"] for i in items], ["shapes.sqt"])
        self.assertEqual(items[0]["textEdit"]["range"], {
            "start": {"line": 0, "character": start + 4},
            "end": {"line": 0, "character": start + 6}})

    def test_completion_range_is_in_utf16(self):
        self.path("helper.sqt", "")
        text = 'let a : string = "😀"; import { b } from "he'
        uri = self.open("u.sqt", text)
        column = len(text.encode("utf-16-le")) // 2
        items = {i["label"]: i for i in self.complete(uri, 0, column)}
        self.assertEqual(items["helper.sqt"]["textEdit"]["range"], {
            "start": {"line": 0, "character": column - 2},
            "end": {"line": 0, "character": column}})

    def test_quote_and_slash_open_nothing_elsewhere(self):
        lines = ["int main() {", '    print("a/");', '    let s : string = "', "    // a/",
                 "    let n : int = 4 /", "    return 0;", "}", ""]
        uri = self.open("t.sqt", "\n".join(lines))
        for line, character, trigger in ((1, 13, "/"), (2, 22, '"'), (3, 9, "/"), (4, 21, "/")):
            self.assertEqual(self.complete(uri, line, character, trigger), [], (line, trigger))
        self.assertTrue(self.complete(uri, 4, 21))  # asked for, a name may follow `/`

    def test_untitled_import_path(self):
        uri = "untitled:Untitled-1"
        self.server.open(uri, 'import { a } from "')
        labels = [i["label"] for i in self.complete(uri, 0, 19, '"')]
        self.assertIn("math", labels)
        self.assertFalse([name for name in labels if name.endswith((".sqt", "/"))])
        self.server.change(uri, 2, 'import { a } from "../')
        self.assertEqual(self.complete(uri, 0, 22, "/"), [])

    def test_definition_of_an_import_path(self):
        library = self.path("lib.sqt", "export int one() { return 1; }\n")
        uri = self.open("main.sqt", 'import { one } from "lib.sqt";\nimport { abs } from "math";\n')
        def target(line):
            return self.server.request("textDocument/definition", {
                "textDocument": {"uri": uri}, "position": {"line": line, "character": 22}})["result"]
        self.assertEqual(target(0)["uri"], uri_of(library))
        self.assertEqual(target(1)["uri"], "saqut-std:/math.sqt")


if __name__ == "__main__":
    SAQUT = os.path.abspath(sys.argv.pop(1))
    unittest.main(verbosity=2)
