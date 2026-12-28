#!/usr/bin/env python3
"""End to end tests of `saqut lsp`. usage: python3 test_lsp.py <path-to-saqut> [unittest args]"""
import glob
import json
import os
import pathlib
import re
import signal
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

    def test_unused_code_is_tagged_as_unnecessary(self):
        text = ('void main() {\n    let never : int = 1;\n    return;\n'
                '    print(2);\n}\n')
        uri = self.open("a.sqt", text)
        found = self.server.wait_for(uri, some)
        self.assertEqual(sorted(d["code"] for d in found),
                         ["UnreachableCode", "UnusedVariable"])
        for one in found:
            self.assertEqual(one["severity"], 2)
            self.assertEqual(one["tags"], [1])
        unused = [d for d in found if d["code"] == "UnusedVariable"][0]
        self.assertEqual(unused["range"], {"start": {"line": 1, "character": 8},
                                           "end": {"line": 1, "character": 13}})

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
        text = 'int main() {\r\n    let _s : string = "ı😀"; nothing();\r\n    return 0;\r\n}\r\n'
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

    def test_names_of_a_missing_import_are_not_reported_again(self):
        uri = self.open("main.sqt",
                        'import { one, two as other, Shape } from "gone.sqt";\n'
                        "int main() {\n    let s : Shape = {side = one()};\n"
                        "    return other() + unrelated;\n}\n")
        messages = [d["message"] for d in self.server.wait_for(uri, some)]
        self.assertEqual(len(messages), 2, messages)
        self.assertIn("cannot read `gone.sqt`", messages[0])
        self.assertIn("`unrelated`", messages[1])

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

    def test_old_cancellations_do_not_use_up_later_ones(self):
        for number in range(1100):
            self.server.notify("$/cancelRequest", {"id": 100000 + number})
        self.server.alive()
        uri = "file:///tmp/cancel.sqt"
        text = "int main() { return 0; }\n" + "".join(
            "int f%d() { return %d; }\n" % (i, i) for i in range(3000))
        # one write: the second request waits behind the first when its cancellation is read
        frames = b""
        for message in (
                {"method": "textDocument/didOpen", "params": {"textDocument": {
                    "uri": uri, "languageId": "saqut", "version": 1, "text": text}}},
                {"id": 7001, "method": "textDocument/documentSymbol",
                 "params": {"textDocument": {"uri": uri}}},
                {"id": 7002, "method": "textDocument/documentSymbol",
                 "params": {"textDocument": {"uri": uri}}},
                {"method": "$/cancelRequest", "params": {"id": 7002}}):
            body = json.dumps(dict(message, jsonrpc="2.0")).encode()
            frames += b"Content-Length: %d\r\n\r\n" % len(body) + body
        self.server.send_bytes(frames)
        self.assertIn("result", self.server.response(7001))
        self.assertEqual(self.server.response(7002)["error"]["code"], -32800)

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

    OPTIONAL = [
        "class Request {",
        "    public size : int;",
        "    private secret : int;",
        "    public Request(size : int) { this.size = size; this.secret = 0; }",
        "    public int read(max : int) { return max; }",
        "    private void hide() {}",
        "    public string toString() { return \"r\"; }",
        "}",
        "struct Point { x : int; y : int; }",
        "int main() {",
        "    let e : opt<Request> = null;",
        "    let p : opt<Point> = null;",
        "    let s : opt<string> = null;",
        "    let a : opt<int[]> = null;",
        "    let m : opt<mutex<int>> = null;",
    ]

    def members(self, typed, name="o.sqt"):
        """The labels after `typed`, the only statement behind the declarations of OPTIONAL."""
        lines = self.OPTIONAL + ["    " + typed, "    return 0;", "}", ""]
        uri = self.open(name, "\n".join(lines))
        items = self.complete(uri, len(self.OPTIONAL), 4 + len(typed))
        return [i["label"] for i in items]

    def test_an_opt_offers_the_members_of_what_it_holds(self):
        labels = self.members("e.")
        for name in ("size", "read", "toString"):
            self.assertIn(name, labels)
        self.assertNotIn("secret", labels)
        self.assertNotIn("hide", labels)
        self.assertEqual(len(labels), len(set(labels)), labels)

    def test_an_opt_member_after_a_typed_letter(self):
        self.assertIn("read", self.members("e.r"))

    def test_an_opt_struct_string_array_and_mutex(self):
        self.assertEqual(sorted(self.members("p.", "p.sqt")), ["x", "y"])
        text = self.members("s.", "s.sqt")
        for name in ("length", "byteLength", "trim", "toString"):
            self.assertIn(name, text)
        array = self.members("a.", "a.sqt")
        for name in ("length", "push", "toString"):
            self.assertIn(name, array)
        self.assertEqual(len(array), len(set(array)), array)
        self.assertEqual(self.members("m.", "m.sqt"), [])

    def test_an_opt_of_an_opt(self):
        lines = ["struct Point { x : int; }", "int main() {",
                 "    let p : opt<opt<Point>> = null;", "    p.", "}", ""]
        uri = self.open("oo.sqt", "\n".join(lines))
        # `opt<opt<T>>` is looked through as far as it goes
        self.assertIn("x", [i["label"] for i in self.complete(uri, 3, 6, ".")])

    def test_signature_and_hover_through_an_opt(self):
        lines = self.OPTIONAL + ["    e.read(1);", "    return 0;", "}", ""]
        uri = self.open("h.sqt", "\n".join(lines))
        number = len(self.OPTIONAL)
        help = self.server.request("textDocument/signatureHelp", {
            "textDocument": {"uri": uri}, "position": {"line": number, "character": 11}})["result"]
        self.assertIn("read(max : int)", str(help))
        where = {"textDocument": {"uri": uri}, "position": {"line": number, "character": 7}}
        hover = self.server.request("textDocument/hover", where)["result"]
        self.assertIn("read(max : int)", str(hover))

    def test_the_opt_hint_only_for_a_member_of_what_it_holds(self):
        lines = self.OPTIONAL + ["    print(e.size);", "    print(e.nothing);",
                                 "    print(e.secret);", "    return 0;", "}", ""]
        uri = self.open("n.sqt", "\n".join(lines))
        found = self.server.wait_for(uri, some)
        messages = {d["range"]["start"]["line"] - len(self.OPTIONAL): d["message"]
                    for d in found if "has no member" in d["message"]}
        self.assertIn("const value : Request = e else { ... };", messages[0])
        self.assertNotIn("take it out", messages[1])
        self.assertNotIn("take it out", messages[2])

    def after_dot(self, name, lines, line):
        """The labels at the end of `lines[line]`, which ends with a `.`."""
        uri = self.open(name, "\n".join(lines))
        return [i["label"] for i in self.complete(uri, line, len(lines[line]), ".")]

    HELD = [
        "class Page {",
        "    public size : int;",
        "    public Page() { this.size = 0; }",
        "    public int read(max : int) { return max; }",
        "    public Result<Page> next() { return new Page(); }",
        "}",
        "Result<Page> get() { return new Page(); }",
        "Result<opt<Page>> maybe() { return null; }",
        "Result<void> run() { return; }",
    ]

    def test_a_result_offers_the_members_of_what_it_holds(self):
        cases = {"r.sqt": "    let r : Result<Page> = get(); r.",
                 "c.sqt": "    get().",
                 "m.sqt": "    let p : Page = new Page(); p.next().",
                 "o.sqt": "    maybe()."}
        for name, typed in cases.items():
            lines = self.HELD + ["void main() {", typed, "}", ""]
            labels = self.after_dot(name, lines, len(self.HELD) + 1)
            for member in ("size", "read", "next"):
                self.assertIn(member, labels, typed)
        lines = self.HELD + ["void main() {", "    run().", "}", ""]
        self.assertEqual(self.after_dot("v.sqt", lines, len(self.HELD) + 1), [])

    def test_signature_hover_and_hint_through_a_result(self):
        lines = self.HELD + ["void main() {", "    get().read(1);", "}", ""]
        uri = self.open("h.sqt", "\n".join(lines))
        number = len(self.HELD) + 1
        help = self.server.request("textDocument/signatureHelp", {
            "textDocument": {"uri": uri}, "position": {"line": number, "character": 15}})["result"]
        self.assertIn("read(max : int)", str(help))
        where = {"textDocument": {"uri": uri}, "position": {"line": number, "character": 11}}
        hover = self.server.request("textDocument/hover", where)["result"]
        self.assertIn("read(max : int)", str(hover))
        found = self.server.wait_for(uri, some)
        self.assertIn("const value : Page = ... catch e { ... };", str(found))

    def test_members_of_a_variable_without_a_value(self):
        declared = {"s.sqt": ("struct Point { x : int; }", "Point", "x"),
                    "k.sqt": ("class Box { public x : int; public Box() { this.x = 1; } }",
                              "Box", "x"),
                    "t.sqt": ("", "string", "length")}
        for name, (before, type, member) in declared.items():
            lines = [before, "int main() {", "    let h : " + type + ";", "    h.", "}", ""]
            self.assertIn(member, self.after_dot(name, lines, 3), name)

    def test_members_of_a_field_read_too_early(self):
        lines = ["class Box { public x : int; public Box() { this.x = 1; } }", "class Holder {",
                 "    public box : Box;", "    public Holder() {", "        this.box.",
                 "    }", "}", ""]
        self.assertIn("x", self.after_dot("f.sqt", lines, 4))

    def test_signature_of_a_method_of_a_variable_without_a_value(self):
        lines = ["class Box { public int read(max : int) { return max; } }", "int main() {",
                 "    let h : Box;", "    h.read(", "}", ""]
        uri = self.open("sh.sqt", "\n".join(lines))
        help = self.server.request("textDocument/signatureHelp", {
            "textDocument": {"uri": uri}, "position": {"line": 3, "character": 11}})["result"]
        self.assertIn("read(max : int)", str(help))

    def test_half_written_declarations_keep_the_server_up(self):
        for number, text in enumerate(("export const", "export let", "export", "export class X { public",
                                       "export int f(")):
            uri = self.open("half%d.sqt" % number, text)
            self.complete(uri, 0, len(text))
            self.server.alive()

    def test_every_cut_of_a_file_keeps_the_server_up(self):
        text = "\n".join([
            "export const limit : int = 3;", "export let seen : bool = false;",
            "export struct Point { x : int; y : int; }", "export enum Color { Red, Green = 2 }",
            "export interface Named { string name(); }",
            "export class Box<T> extends Base implements Named { public static const size : int = 1;",
            "    private v : T; public Box(v : T) { super(); this.v = v; } public string name() { return \"b\"; } }",
            'extern optional "libz.so.1" as zlib { c_ulong compressBound(n : c_ulong); }',
            "export Result<opt<Point>> find(all : int[], f : function<int, int>) {",
            "    for (const n : int in all) { switch (n) { case 1: break; default: continue; } }",
            "    let p : Point = { x = 1, y = 2 }; return p; }",
            "int main() { const b : Box<int> = new Box<int>(1); print(b.name()); return 0; }", ""])
        uri = self.open("cut.sqt", "")
        ends = [found.end() for found in re.finditer(r"\w+|[^\w\s]", text)]
        started = time.time()
        for version, end in enumerate(ends, start=2):
            part = text[:end]
            self.server.change(uri, version, part)
            line = part.count("\n")
            column = len(part) - part.rfind("\n") - 1
            self.complete(uri, line, column)
            self.server.request("textDocument/hover", {
                "textDocument": {"uri": uri},
                "position": {"line": line, "character": max(0, column - 1)}})
        self.server.alive()
        self.assertLess(time.time() - started, 60 * SLOWDOWN)

    def test_a_crash_says_where_it_was(self):
        uri = self.open("c.sqt", GOOD)
        self.server.request("textDocument/hover", {
            "textDocument": {"uri": uri}, "position": {"line": 0, "character": 4}})
        self.server.process.send_signal(signal.SIGSEGV)
        self.assertEqual(self.server.process.wait(timeout=20), -signal.SIGSEGV)
        report = self.server.errors()
        self.assertRegex(report, r"saqut lsp \S+ crashed: SIGSEGV")
        self.assertIn("while handling: textDocument/hover " + uri + ", line 1 column 5", report)
        self.assertIn("stack:\n", report)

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
                     "throw", "finally", "operator", "typeof", "instanceof", "macro"):
            self.assertNotIn(word, offered)

    def test_defer(self):
        lines = ["int main() {", "    let word : string = \"a\";", "    defer print(word);",
                 "    defer {", "        print(wo", "    }", "    de", "    return 0;", "}", ""]
        uri = self.open("d.sqt", "\n".join(lines))
        self.assertIn("word", [i["label"] for i in self.complete(uri, 4, 16)])
        self.assertIn("defer", [i["label"] for i in self.complete(uri, 6, 6)])
        where = {"textDocument": {"uri": uri}, "position": {"line": 2, "character": 17}}
        self.assertIn("string", str(self.server.request("textDocument/hover", where)["result"]))
        definition = self.server.request("textDocument/definition", where)["result"]
        self.assertIn("'line': 1", str(definition))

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


    # ---- the hover of a type name lists its members

    def hovered(self, uri, text, marked):
        """The code of the hover at `|` of `marked`, a part of one line of `text`."""
        column = marked.index("|")
        piece = marked.replace("|", "")
        for number, line in enumerate(text.split("\n")):
            if piece in line:
                character = len(line[:line.index(piece) + column].encode("utf-16-le")) // 2
                result = self.server.request("textDocument/hover", {
                    "textDocument": {"uri": uri},
                    "position": {"line": number, "character": character}})["result"]
                value = result["contents"]["value"]
                self.assertTrue(value.startswith("```saqut\n"), value)
                return value[len("```saqut\n"):value.index("\n```")]
        self.fail("no " + piece)

    def check_hover(self, text, marked, expected):
        uri = self.open("a.sqt", text)
        self.server.wait_for(uri, lambda params: True)
        self.assertEqual(self.hovered(uri, text, marked), expected)

    def test_narrowed_opt_shows_and_completes_the_value(self):
        text = ('struct Point { x : int; }\n'
                'opt<Point> find() { return null; }\n'
                'int main() {\n'
                '    let point : opt<Point> = find();\n'
                '    if (point != null) { return point.x; }\n'
                '    return 0;\n'
                '}\n')
        self.check_hover(text, "return poi|nt.x", "let point : Point")
        uri = uri_of(self.root / "a.sqt")
        self.assertEqual(self.hovered(uri, text, "if (poi|nt != null)"), "let point : opt<Point>")
        column = text.split("\n")[4].index("point.x") + len("point.")
        items = self.server.request("textDocument/completion", {
            "textDocument": {"uri": uri}, "position": {"line": 4, "character": column}})["result"]
        items = items["items"] if isinstance(items, dict) else items
        self.assertIn("x", [item["label"] for item in items])

    def test_hover_lists_every_value_of_an_enum(self):
        text = ("// Commands.\nenum Command {\n    Run, // runs\n    Build = 0x10,\n    Test\n}\n"
                "int main() { let c : Command = Command.Run; return 0; }\n")
        expected = "enum Command {\n    Run,\n    Build = 0x10,\n    Test,\n}"
        self.check_hover(text, "enum Com|mand", expected)
        uri = uri_of(self.root / "a.sqt")
        self.assertEqual(self.hovered(uri, text, "c : Com|mand"), expected)
        self.assertEqual(self.hovered(uri, text, "= Com|mand.Run"), expected)
        self.assertEqual(self.hovered(uri, text, "Command.R|un"), "Command.Run = 0")

    def test_hover_does_not_shorten_a_long_enum(self):
        names = ["V%d" % i for i in range(200)]
        text = "enum Long { " + ", ".join(names) + " }\nint main() { return 0; }\n"
        self.check_hover(text, "enum Lo|ng",
                         "enum Long {\n" + "".join("    %s,\n" % n for n in names) + "}")

    def test_hover_of_a_class_shows_signatures_only(self):
        text = ("interface Named { string label(); }\nclass Base { public Base() {} }\n"
                "class Item extends Base implements Named {\n    public name : string;\n"
                "    count : int = 3; // not shown\n    public { size : int; }\n"
                "    Item(name : string) { this.name = name; this.size = 1; }\n"
                "    public string label() { return \"secret\"; }\n"
                "    private void put(a : int,\n        // why\n        b : int) {}\n"
                "    void put(a : string) {}\n}\n"
                "int main() { let i : Item = new Item(\"x\"); return 0; }\n")
        expected = ("class Item extends Base implements Named {\n    public name : string;\n"
                    "    private count : int;\n    public size : int;\n"
                    "    Item(name : string);\n    public string label();\n"
                    "    private void put(a : int, b : int);\n"
                    "    private void put(a : string);\n}")
        self.check_hover(text, "class It|em", expected)
        uri = uri_of(self.root / "a.sqt")
        self.assertEqual(self.hovered(uri, text, "i : It|em"), expected)
        self.assertNotIn("secret", expected)
        self.assertEqual(self.hovered(uri, text, "implements Na|med"),
                         "interface Named {\n    string label();\n}")

    def test_hover_of_generic_empty_and_mutual_types(self):
        text = ("class Box<T> {\n    public v : T;\n    Box(v : T) { this.v = v; }\n}\n"
                "struct Empty {}\nstruct Tree { leaf : opt<Leaf>; } // ağaç 🌳\n"
                "struct Leaf { root : opt<Tree>; }\n"
                "int main() { let b : Box<int> = new Box<int>(1); let e : opt<Empty> = null;\n"
                "    let a : opt<Tree> = null; return 0; }\n")
        self.check_hover(text, "b : Bo|x<int>",
                         "class Box<T> {\n    public v : T;\n    Box(v : T);\n}\n"
                         "// here: Box<int>")
        uri = uri_of(self.root / "a.sqt")
        self.assertEqual(self.hovered(uri, text, "opt<Em|pty>"), "struct Empty {}")
        self.assertEqual(self.hovered(uri, text, "opt<Tr|ee> = null"),
                         "struct Tree {\n    leaf : opt<Leaf>;\n}")
        self.assertEqual(self.hovered(uri, text, "leaf : opt<Le|af>"),
                         "struct Leaf {\n    root : opt<Tree>;\n}")

    def test_hover_of_an_imported_and_a_standard_type(self):
        self.path("lib.sqt", "export enum Color { Red, Green }\n")
        text = ('import { Color } from "lib.sqt";\nimport { File } from "fs";\n'
                'import { Map, MapIterator } from "map";\n'
                "int main() { let m : Map<int, int> = new Map<int, int>(); return 0; }\n")
        self.check_hover(text, "{ Co|lor", "enum Color {\n    Red,\n    Green,\n}")
        uri = uri_of(self.root / "a.sqt")
        self.assertEqual(self.hovered(uri, text, "{ Fi|le"),
                         "struct File {\n    id : long;\n    path : string;\n}")
        shown = self.hovered(uri, text, "m : Ma|p<")
        self.assertIn("public void set(", shown)
        self.assertNotIn("private", shown)
        self.assertNotIn("entryAt", shown)
        self.assertNotIn("return", shown)
        self.assertIn("public bool next();", self.hovered(uri, text, "Map, MapIte|rator"))

    def test_hover_of_the_built_in_error_type(self):
        text = "int main() { let _e : ErrorType = ErrorType.Other; return 0; }\n"
        uri = self.open("a.sqt", text)
        self.server.wait_for(uri, none)
        shown = self.hovered(uri, text, "_e : Error|Type")
        self.assertTrue(shown.startswith("enum ErrorType {\n    Other,\n    NotFound,\n"), shown)
        self.assertTrue(shown.endswith("    LimitReached,\n}"), shown)

    def test_hover_of_an_extern_block_lists_its_functions(self):
        text = ('extern optional "libz.so.1" as z {\n    c_ulong compressBound(n : c_ulong);\n}\n'
                "int main() { z.load() catch e { return 1; }; return 0; }\n")
        expected = ('extern optional "libz.so.1" as z {\n'
                    "    c_ulong compressBound(n : c_ulong);\n}")
        self.check_hover(text, "as |z", expected)
        self.assertEqual(self.hovered(uri_of(self.root / "a.sqt"), text, "{ |z.load"), expected)

    def test_hover_of_a_half_written_class(self):
        text = "class Half {\n    public a : ;\n    public void f( {\n    b :\n"
        uri = self.open("a.sqt", text)
        self.server.wait_for(uri, some)
        shown = self.hovered(uri, text, "class Ha|lf")
        self.assertTrue(shown.startswith("class Half"), shown)

    def test_completion_keeps_a_type_on_one_line(self):
        text = "enum Command { Run, Build }\nint main() { let c : Comm\n return 0; }\n"
        uri = self.open("a.sqt", text)
        self.server.wait_for(uri, some)
        items = self.server.request("textDocument/completion", {
            "textDocument": {"uri": uri}, "position": {"line": 1, "character": 25}})["result"]
        items = items["items"] if isinstance(items, dict) else items
        found = [i for i in items if i["label"] == "Command"]
        self.assertEqual(found[0]["detail"], "enum Command")


# how many times slower than a normal build this one may be (CMakeLists.txt: sanitizers)
SLOWDOWN = int(os.environ.get("SAQUT_TEST_SLOWDOWN", "1"))

if __name__ == "__main__":
    SAQUT = os.path.abspath(sys.argv.pop(1))
    unittest.main(verbosity=2)
