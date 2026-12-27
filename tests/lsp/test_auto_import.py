#!/usr/bin/env python3
"""Automatic imports of `saqut lsp`: completion, quick fix and hints. Every edit the server sends is
applied and the resulting file is compiled with `saqut check`.
usage: python3 test_auto_import.py <path-to-saqut> [unittest args]"""
import os
import pathlib
import subprocess
import sys
import tempfile
import time
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from client import Server, uri_of  # noqa: E402

SAQUT = None


def offset_of(text, position):
    """The index in `text` of an LSP position (UTF-16 columns)."""
    start = 0
    for _ in range(position["line"]):
        start = text.index("\n", start) + 1
    units, index = 0, start
    while units < position["character"]:
        units += len(text[index].encode("utf-16-le")) // 2
        index += 1
    return index


def position_of(text, offset):
    before = text[:offset]
    line = before[before.rfind("\n") + 1:]
    return {"line": before.count("\n"), "character": len(line.encode("utf-16-le")) // 2}


def apply(text, edits):
    spans = sorted(((offset_of(text, e["range"]["start"]), offset_of(text, e["range"]["end"]),
                     e["newText"]) for e in edits), key=lambda s: (s[0], s[1]), reverse=True)
    for begin, end, new in spans:
        text = text[:begin] + new + text[end:]
    return text


class AutoImportCase(unittest.TestCase):
    workspace = False

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="saqut imp ığ ")
        self.addCleanup(self.directory.cleanup)
        self.root = pathlib.Path(self.directory.name).resolve()
        params = {"workspaceFolders": [{"uri": uri_of(self.root), "name": "w"}]} \
            if self.workspace else None
        self.server = Server(SAQUT, params=params)
        self.addCleanup(self.server.kill)
        self.version = {}

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text.encode("utf-8"))
        return path

    def open(self, name, text):
        uri = uri_of(self.write(name, text))
        self.server.open(uri, text)
        return uri

    def complete_raw(self, uri, text, offset):
        return self.server.request("textDocument/completion", {
            "textDocument": {"uri": uri}, "position": position_of(text, offset)})["result"]

    def complete(self, marked, name="main.sqt"):
        """`|` in `marked` is the cursor. Returns (uri, text, offset, items)."""
        offset = marked.index("|")
        text = marked[:offset] + marked[offset + 1:]
        uri = self.open(name, text)
        result = self.complete_raw(uri, text, offset)
        items = result["items"] if isinstance(result, dict) else result
        return uri, text, offset, items

    def imported(self, items, label=None):
        return [i for i in items if "additionalTextEdits" in i and label in (None, i["label"])]

    def check(self, name, text):
        self.write(name, text)
        run = subprocess.run([SAQUT, "check", str(self.root / name)], capture_output=True,
                             text=True)
        self.assertEqual(run.returncode, 0, run.stderr + "\n---\n" + text)

    def choose(self, marked, label, origin, name="main.sqt", finish=None):
        """Accepts the suggestion as the editor does and compiles the result."""
        _, text, offset, items = self.complete(marked, name)
        found = [i for i in self.imported(items, label) if i["labelDetails"]["description"] == origin]
        self.assertEqual(len(found), 1, [(i["label"], i.get("labelDetails")) for i in items])
        begin = offset
        while begin and (text[begin - 1].isalnum() or text[begin - 1] == "_"):
            begin -= 1
        word = {"range": {"start": position_of(text, begin), "end": position_of(text, offset)},
                "newText": label}
        result = apply(text, found[0]["additionalTextEdits"] + [word])
        if finish is not None:
            result = finish(result)
        self.check(name, result)
        return result


def main_using(call, head=""):
    return head + "int main() {\n    " + call + "\n    return 0;\n}\n"


class CompletionTest(AutoImportCase):
    def test_no_import_yet(self):
        result = self.choose(main_using('let r : Result<byte[]> = readF|("a");'), "readFile", "fs")
        self.assertEqual(result, 'import { readFile } from "fs";\n\n'
                         + main_using('let r : Result<byte[]> = readFile("a");'))

    def test_item_looks_like_hover(self):
        _, _, _, items = self.complete(main_using("sqr|"))
        item = self.imported(items, "sqrt")[0]
        self.assertEqual(item["labelDetails"], {"description": "math"})
        self.assertEqual(item["detail"], "double sqrt(n : double)")
        self.assertTrue(item["sortText"].startswith("~"))
        self.write("h.sqt", "")
        text = 'import { sqrt } from "math";\n' + main_using("let d : double = sqrt(2.0);")
        uri = self.open("h.sqt", text)
        hover = self.server.request("textDocument/hover", {
            "textDocument": {"uri": uri},
            "position": position_of(text, text.rindex("sqrt") + 1)})["result"]
        self.assertIn(item["detail"], hover["contents"]["value"])
        self.assertIn(item.get("documentation", ""), hover["contents"]["value"])

    def test_names_in_scope_sort_first(self):
        _, _, _, items = self.complete(main_using("let readable : int = 1;\n    rea|"))
        keys = [i.get("sortText", i["label"]) for i in items]
        local = items[[i["label"] for i in items].index("readable")]
        for item in self.imported(items):
            self.assertLess(local.get("sortText", local["label"]), item["sortText"], keys)

    def test_every_standard_name_compiles(self):
        _, _, _, items = self.complete(main_using("|"))
        found = self.imported(items)
        self.assertGreater(len(found), 40)
        by_module = {}
        for item in found:
            by_module.setdefault(item["labelDetails"]["description"], []).append(item["label"])
        for module, names in by_module.items():
            lines = "".join('import { %s } from "%s";\n' % (n, module) for n in names)
            self.check("all.sqt", lines + main_using(""))

    def test_same_module_one_line(self):
        result = self.choose('import { writeFile } from "fs";\n' + main_using('readF|("a");'),
                             "readFile", "fs")
        self.assertIn('import { writeFile, readFile } from "fs";\n', result)
        self.assertEqual(result.count("import"), 1)

    def test_same_module_tight_braces(self):
        result = self.choose('import {writeFile} from "fs";\n' + main_using('readF|("a");'),
                             "readFile", "fs")
        self.assertIn('import {writeFile, readFile} from "fs";\n', result)

    def test_new_line_follows_the_tight_style(self):
        result = self.choose('import {sqrt} from "math";\n' + main_using('readF|("a");'),
                             "readFile", "fs")
        self.assertIn('import {sqrt} from "math";\nimport {readFile} from "fs";\n', result)

    def test_same_module_many_lines(self):
        head = 'import {\n  writeFile,\n  appendFile\n} from "fs";\n'
        result = self.choose(head + main_using('readF|("a");'), "readFile", "fs")
        self.assertIn('  appendFile,\n  readFile\n} from "fs";', result)

    def test_same_module_many_lines_with_comments(self):
        head = 'import {\n    writeFile, // out\n    appendFile // more\n} from "fs";\n'
        result = self.choose(head + main_using('readF|("a");'), "readFile", "fs")
        self.assertIn('    appendFile, // more\n    readFile\n} from "fs";', result)

    def test_trailing_comma(self):
        # a list may not end with a comma: the name goes behind it and the file compiles again
        for head in ('import { writeFile, } from "fs";\n',
                     'import {\n    writeFile,\n} from "fs";\n'):
            result = self.choose(head + main_using('readF|("a");'), "readFile", "fs")
            self.assertEqual(result.count("import"), 1)

    def test_empty_braces(self):
        result = self.choose('import {} from "fs";\n' + main_using('readF|("a");'),
                             "readFile", "fs")
        self.assertIn('import {readFile} from "fs";\n', result)

    def test_behind_the_last_import(self):
        head = 'import { sqrt } from "math"; // roots\nimport { exit } from "process";\n\n'
        result = self.choose(head + main_using('readF|("a");'), "readFile", "fs")
        self.assertTrue(result.startswith(head.rstrip("\n") + '\nimport { readFile } from "fs";\n'))

    def test_behind_the_header_comment(self):
        result = self.choose("// A program.\n// Second line.\n\n" + main_using('readF|("a");'),
                             "readFile", "fs")
        self.assertTrue(result.startswith(
            '// A program.\n// Second line.\n\nimport { readFile } from "fs";\n\nint main'))

    def test_documentation_stays_with_its_declaration(self):
        result = self.choose("/* header */\n\n// The entry.\n" + main_using('readF|("a");'),
                             "readFile", "fs")
        self.assertTrue(result.startswith(
            '/* header */\n\nimport { readFile } from "fs";\n\n// The entry.\nint main'))

    def test_crlf(self):
        for head in ("", 'import { writeFile } from "fs";\r\n', "// h\r\n\r\n",
                     'import { sqrt } from "math";\r\n',
                     'import {\r\n    writeFile\r\n} from "fs";\r\n'):
            text = head + main_using('readF|("a");').replace("\n", "\r\n")
            result = self.choose(text, "readFile", "fs")
            self.assertNotIn("\n", result.replace("\r\n", ""), repr(result))

    def test_utf16_columns(self):
        line = 'let s : string = "ığ😀"; let r : Result<byte[]> = readF|(s);'
        result = self.choose(main_using(line), "readFile", "fs")
        self.assertIn('"ığ😀"; let r : Result<byte[]> = readFile(s);', result)

    def test_half_written_line(self):
        _, _, _, items = self.complete("int main() {\n    let x : string = readF|\n}\n")
        self.assertEqual(len(self.imported(items, "readFile")), 1)

    def test_names_of_the_file_are_not_offered(self):
        for source in (main_using("let sqrt : int = 1;\n    sqr|"),
                       "void f(sqrt : int) {\n    sqr|\n}\n",
                       "int sqrt() { return 1; }\n" + main_using("sqr|"),
                       'import { sqrt } from "math";\n' + main_using("sqr|"),
                       'import { sqrt } from "nowhere.sqt";\n' + main_using("sqr|"),
                       'import { floor as sqrt } from "math";\n' + main_using("sqr|"),
                       "const sqrt : int = 1;\n" + main_using("sqr|")):
            _, _, _, items = self.complete(source)
            self.assertEqual(self.imported(items, "sqrt"), [], source)

    def test_places_without_imports(self):
        for source in (main_using("let s : string = \"a\";\n    s.sqr|"),
                       main_using("// sqr|"), main_using("/* sqr| */"),
                       main_using('print("sqr|");'), 'import { sqr| } from "math";\n',
                       'import { sqrt } from "sqr|";\n', main_using("let sqr|"),
                       main_using("int sqr|"), "struct sqr|", "int f(n : int, int sqr|"):
            _, _, _, items = self.complete(source)
            self.assertEqual(self.imported(items), [], source)

    def test_type_position_offers_types_only(self):
        self.write("qshapes.sqt", "export struct Qshape { side : int; }\n"
                   "export class Qshade { }\nexport int qshout() { return 1; }\n"
                   "export enum Qshine { A }\n")
        _, _, _, items = self.complete(main_using("let s : Qsh|"))
        self.assertEqual(sorted(i["label"] for i in self.imported(items)),
                         ["Qshade", "Qshape", "Qshine"])
        result = self.choose(main_using("let s : Qsha|pe = {side = 1};"), "Qshape", "qshapes.sqt",
                             finish=lambda text: text.replace("Qshapepe", "Qshape"))
        self.assertIn('import { Qshape } from "qshapes.sqt";', result)
        _, _, _, items = self.complete(main_using("let s : Qshade = new Qsh|"), "n.sqt")
        self.assertEqual([i["label"] for i in self.imported(items)], ["Qshade"])

    def test_same_name_in_two_files(self):
        for name in ("one.sqt", "two.sqt"):
            self.write(name, "export int twin() { return 1; }\n")
        _, _, _, items = self.complete(main_using("twi|"))
        self.assertEqual([i["labelDetails"]["description"] for i in self.imported(items, "twin")],
                         ["one.sqt", "two.sqt"])
        self.choose(main_using("twi|();"), "twin", "two.sqt")

    def test_private_names_and_standard_members(self):
        self.write("p.sqt", "int hidden() { return 1; }\nexport int __secret() { return 1; }\n")
        _, _, _, items = self.complete(main_using("|"))
        labels = [i["label"] for i in self.imported(items)]
        for label in ("hidden", "__secret", "toString", "indexOf", "fsRead"):
            self.assertNotIn(label, labels)

    def test_exported_values(self):
        self.write("v.sqt", "export const limit : int = 3;\nexport let counter : int = 0;\n")
        self.choose(main_using("let a : int = limi|;"), "limit", "v.sqt")
        self.choose(main_using("counte| = 1;"), "counter", "v.sqt")

    def test_folders_with_spaces_and_turkish_letters(self):
        self.write("alt klasör/yardımcı {1}.sqt", "export int helper() { return 1; }\n")
        result = self.choose(main_using("helpe|();"), "helper", "alt klasör/yardımcı {{1}}.sqt")
        self.assertIn('from "alt klasör/yardımcı {{1}}.sqt";', result)

    def test_existing_import_of_a_file_is_extended(self):
        self.write("u.sqt", "export int one() { return 1; }\nexport int two() { return 2; }\n")
        result = self.choose('import { one } from "./u.sqt";\n' + main_using("tw|();"),
                             "two", "u.sqt")
        self.assertIn('import { one, two } from "./u.sqt";', result)

    def test_file_that_imports_back(self):
        # DECISIONS.md K-46: modules may import each other
        self.write("back.sqt", 'import { local } from "main.sqt";\n'
                   "export int back() { return local(); }\n")
        self.choose("export int local() { return 1; }\n" + main_using("bac|();"), "back",
                    "back.sqt")

    def test_broken_other_file(self):
        self.write("broken.sqt", "export int fine() { return 1; }\nexport int bad( {\n")
        self.write("garbage.sqt", "}}}} ((( \"\n")
        _, _, _, items = self.complete(main_using("fin|"))
        self.assertEqual(len(self.imported(items, "fine")), 1)
        self.server.alive()

    def test_created_changed_and_deleted_files(self):
        uri, text, offset, items = self.complete(main_using("qfres|"))
        self.assertEqual(self.imported(items, "qfresh"), [])
        path = self.write("new.sqt", "export int qfresh() { return 1; }\n")
        found = lambda: [i["label"] for i in self.imported(self.complete_raw(uri, text, offset))]
        self.assertIn("qfresh", found())
        path.write_text("export int qfreshest() { return 1; }\n")
        self.assertEqual(found(), ["qfreshest"])
        path.unlink()
        self.assertEqual(found(), [])

    def test_editor_text_counts(self):
        uri, text, offset, _ = self.complete(main_using("qunsa|"))
        other = self.open("other.sqt", "int a() { return 1; }\n")
        self.server.change(other, 2, "export int qunsaved() { return 1; }\n")
        labels = [i["label"] for i in self.imported(self.complete_raw(uri, text, offset))]
        self.assertEqual(labels, ["qunsaved"])
        self.server.notify("textDocument/didClose", {"textDocument": {"uri": other}})
        self.assertEqual(self.imported(self.complete_raw(uri, text, offset)), [])

    def test_skipped_folders(self):
        for folder in (".hidden", "node_modules", "build", "build-release"):
            self.write(folder + "/x.sqt", "export int skipped() { return 1; }\n")
        os.symlink(str(self.root), str(self.root / "loop"))
        self.write("kept/y.sqt", "export int skippedNot() { return 1; }\n")
        _, _, _, items = self.complete(main_using("skip|"))
        self.assertEqual([i["labelDetails"]["description"] for i in self.imported(items)],
                         ["kept/y.sqt"])

    def test_too_many_candidates_ask_again(self):
        self.write("many.sqt", "".join("export int many%03d() { return 1; }\n" % i
                                       for i in range(150)))
        uri, text, offset, _ = self.complete(main_using("man|"))
        result = self.complete_raw(uri, text, offset)
        self.assertTrue(result["isIncomplete"])
        self.assertEqual(len(self.imported(result["items"])), 100)
        text = main_using("many14")
        self.server.change(uri, 2, text)
        result = self.complete_raw(uri, text, text.index("many14") + 6)
        names = [i["label"] for i in self.imported(result)]  # a plain list: complete
        self.assertIn("many140", names)
        self.assertNotIn("many099", names)


class WorkspaceTest(AutoImportCase):
    workspace = True

    def test_parent_folder(self):
        self.write("shared/top.sqt", "export int topmost() { return 1; }\n")
        self.write("top2.sqt", "export int topmost2() { return 1; }\n")
        result = self.choose(main_using("topmos|();"), "topmost", "../shared/top.sqt",
                             name="app/main.sqt")
        self.assertIn('from "../shared/top.sqt";', result)
        self.choose(main_using("topmost|();"), "topmost2", "../top2.sqt", name="app/b.sqt",
                    finish=lambda text: text.replace("topmost();", "topmost2();"))


class QuickFixTest(AutoImportCase):
    def diagnose(self, text, name="main.sqt"):
        uri = self.open(name, text)
        return uri, self.server.wait_for(uri, lambda p: bool(p["diagnostics"]))

    def actions(self, uri, diagnostic):
        return self.server.request("textDocument/codeAction", {
            "textDocument": {"uri": uri}, "range": diagnostic["range"],
            "context": {"diagnostics": [diagnostic]}})["result"]

    def fix(self, text, titles, name="main.sqt"):
        uri, diagnostics = self.diagnose(text, name)
        found = self.actions(uri, diagnostics[0])
        self.assertEqual([a["title"] for a in found], titles, diagnostics)
        for action in found:
            self.assertEqual(action["kind"], "quickfix")
        return uri, diagnostics, found

    def test_foreign_words(self):
        for word, keyword in (("var", "let"), ("auto", "let"), ("final", "const"),
                              ("val", "const")):
            text = main_using("%s x = 1;" % word)
            name = word + ".sqt"  # a document is opened once
            uri, _, found = self.fix(text, ["Write `%s` instead" % keyword], name)
            self.check(name, apply(text, found[0]["edit"]["changes"][uri]))

    def test_foreign_word_without_a_shown_type(self):
        text = main_using("var x = main();")
        uri, _, found = self.fix(text, ["Write `let` instead"])
        fixed = apply(text, found[0]["edit"]["changes"][uri])
        self.assertIn("let x = main();", fixed)
        _, diagnostics = self.diagnose(fixed, "fixed.sqt")
        self.assertIn("has no type", diagnostics[0]["message"])

    def test_capability(self):
        self.assertEqual(self.server.capabilities["codeActionProvider"],
                         {"codeActionKinds": ["quickfix"]})

    def test_unknown_function(self):
        text = main_using('readFile("a");')
        uri, _, found = self.fix(text, ['Import `readFile` from "fs"'])
        self.check("main.sqt", apply(text, found[0]["edit"]["changes"][uri]))

    def test_unknown_type(self):
        self.write("json.sqt", "export class JSONNode { }\n")
        text = main_using("let n : JSONNode = new JSONNode();")
        uri, diagnostics, found = self.fix(text, ['Import `JSONNode` from "json.sqt"'])
        self.assertEqual(diagnostics[0]["message"],
                         "unknown type `JSONNode`\n"
                         'import it: import { JSONNode } from "json.sqt";')
        self.check("main.sqt", apply(text, found[0]["edit"]["changes"][uri]))

    def test_unknown_name(self):
        text = main_using("let d : double = PI;\n    print(d);")
        uri, diagnostics, found = self.fix(text, ['Import `PI` from "math"'])
        self.assertIn('import it: import { PI } from "math";', diagnostics[0]["message"])
        self.check("main.sqt", apply(text, found[0]["edit"]["changes"][uri]))

    def test_not_exported(self):
        self.write("json.sqt", "class JSONNode { }\n")
        _, diagnostics, _ = self.fix(main_using("let n : JSONNode = null;"), [])
        self.assertEqual(diagnostics[0]["message"], "unknown type `JSONNode`\n"
                         "`JSONNode` is in json.sqt but is not exported")

    def test_nothing_is_made_up(self):
        _, diagnostics, _ = self.fix(main_using("nowhere();"), [])
        self.assertEqual(diagnostics[0]["message"], "unknown function `nowhere`")

    def test_at_most_three_places(self):
        for i in range(4):
            self.write("f%d.sqt" % i, "export int many() { return 1; }\n")
        _, diagnostics, _ = self.fix(main_using("many();"),
                                     ['Import `many` from "f%d.sqt"' % i for i in range(4)])
        self.assertEqual(diagnostics[0]["message"].split("\n")[1],
                         'import it: import { many } from "f0.sqt"; or import { many } from '
                         '"f1.sqt"; or import { many } from "f2.sqt";')

    def test_kind_must_fit(self):
        self.write("k.sqt", "export int thing() { return 1; }\n")
        self.fix(main_using("let t : thing = null;"), [])


class CommandLineHintTest(unittest.TestCase):
    def run_saqut(self, command, source):
        with tempfile.TemporaryDirectory() as directory:
            pathlib.Path(directory, "json.sqt").write_text("export class JSONNode { }\n")
            path = pathlib.Path(directory, "a.sqt")
            path.write_text(source)
            return subprocess.run([SAQUT] + command + [str(path)], capture_output=True,
                                  text=True).stderr

    def test_standard_modules_only(self):
        for command in (["check"], []):
            errors = self.run_saqut(command, main_using('readFile("a");'))
            self.assertIn('  hint: import it: import { readFile } from "fs";', errors)
            errors = self.run_saqut(command, main_using("let n : JSONNode = null;"))
            self.assertNotIn("import it", errors)

    def test_the_editor_and_the_command_line_agree(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory).resolve()
            (root / "b.sqt").write_text("export int twice() { return 2; }\n")
            (root / "a.sqt").write_text("export int twice() { return 2; }\n"
                                        "export int once() { return 1; }\n")
            path = root / "main.sqt"
            text = ('import { once } from "a.sqt";\nimport { x } from "b.sqt";\n'
                    + main_using("twice(); once();"))
            path.write_text(text)
            errors = subprocess.run([SAQUT, "check", str(path)], capture_output=True,
                                    text=True).stderr
            server = Server(SAQUT)
            self.addCleanup(server.kill)
            server.open(uri_of(path), text)
            found = server.wait_for(uri_of(path), lambda p: bool(p["diagnostics"]))
            hint = [d["message"].split("\n")[1] for d in found
                    if "twice" in d["message"]][0]
            self.assertEqual(hint, 'import it: import { twice } from "a.sqt"; or import '
                                   '{ twice } from "b.sqt";')
            self.assertIn("  hint: " + hint, errors)

    def test_type_of_a_standard_module(self):
        errors = self.run_saqut(["check"], main_using("let s : CycleStats = null;"))
        self.assertIn('import { CycleStats } from "memory";', errors)


class TimingTest(AutoImportCase):
    def test_500_files(self):
        for i in range(500):
            self.write("d%02d/f%03d.sqt" % (i % 20, i), "".join(
                "// Item %d.\nexport int item%d_%d(a : int) { return a; }\n" % (k, i, k)
                for k in range(8)))
        text = main_using("ret")
        offset = text.index("ret\n") + 3
        uri = self.open("main.sqt", text)
        times = []
        for _ in range(6):
            start = time.time()
            self.complete_raw(uri, text, offset)
            times.append((time.time() - start) * 1000)
        print("\n  500 files, completion: first %.0f ms, then %s ms"
              % (times[0], " ".join("%.0f" % t for t in times[1:])))
        self.assertLess(max(times[1:]), 1000)
        # 60 undefined names in one check: the folder is read once for all of them
        start = time.time()
        self.server.change(uri, 2, main_using("".join("item%d_0(1); " % i for i in range(60))))
        self.server.wait_for(uri, lambda p: p.get("version") == 2 and len(p["diagnostics"]) == 60)
        spent = (time.time() - start) * 1000
        print("  500 files, check with 60 undefined names and their hints: %.0f ms" % spent)
        self.assertLess(spent, 1500)


if __name__ == "__main__":
    SAQUT = os.path.abspath(sys.argv.pop(1))
    unittest.main()
