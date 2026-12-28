#!/usr/bin/env python3
"""`saqut lsp`: the quick fixes made from the hints of diagnostics.
usage: python3 test_hint_actions.py <path-to-saqut> [unittest args]"""
import subprocess

import feature_case
from feature_case import BROKEN, Case
from test_range_formatting import apply


class HintActionTest(Case):
    def actions(self, text, line, name="a.sqt"):
        uri = self.open(name, text)
        found = self.ask("textDocument/codeAction", uri, context={"diagnostics": []}, range={
            "start": {"line": line, "character": 0}, "end": {"line": line, "character": 0}})
        return {a["title"]: a["edit"]["changes"][uri] for a in found}

    def fixed(self, text, line, title, name="a.sqt"):
        result = apply(text, self.actions(text, line, name)[title])
        path = self.write("fixed_" + name, result)
        check = subprocess.run([feature_case.SAQUT, "check", str(path)], capture_output=True,
                               text=True, timeout=60)
        self.assertEqual(check.returncode, 0, result + check.stdout + check.stderr)
        self.assertNotIn("warning", check.stdout + check.stderr, result)
        return result

    def test_missing_semicolon(self):
        text = 'int main() {\n    let g = "😀"\n    print(g);\n    return 0;\n}\n'
        self.assertIn('"😀";\n', self.fixed(text, 1, "Add `;`"))

    def test_unused_imports(self):
        for number, (names, left) in enumerate([("abs", None), ("abs, max", "{ max }"),
                                                ("max, abs", "{ max }"),
                                                ("min, abs, max", "{ min, max }")]):
            body = "".join("print(%s(1, 2));" % n for n in ("min", "max") if n in names)
            text = 'import { %s } from "math";\nint main() { %s return 0; }\n' % (names, body)
            result = self.fixed(text, 0, "Remove unused import `abs`", "u%d.sqt" % number)
            if left is None:
                self.assertEqual(result, "int main() {  return 0; }\n")
            else:
                self.assertIn(left, result)

    def test_ignored_result(self):
        text = ('Result<int> load() { return Error("no"); }\n'
                "int main() {\n    load();\n    return 0;\n}\n")
        result = self.fixed(text, 2, "Handle the failure with `catch e { }`")
        self.assertIn("    load() catch e {\n        print(e.message);\n    };\n", result)
        self.assertNotIn("Pass the failure up with `?`", self.actions(text, 2))

    def test_the_error_name_is_free(self):
        text = ('Result<void> save() { return Error("no"); }\n'
                "Result<void> run() {\n    let e = 1;\n    save();\n    print(e);\n    return;\n}\n"
                "int main() {\n    run() catch x { print(x.message); };\n    return 0;\n}\n")
        self.assertIn("catch failure {",
                      self.fixed(text, 3, "Handle the failure with `catch failure { }`"))
        self.assertIn("save()?;", self.fixed(text, 3, "Pass the failure up with `?`"))

    def test_nothing_on_other_lines(self):
        text = "int main() {\n    let a = 1\n    return a;\n}\n"
        self.assertEqual(self.actions(text, 3), {})

    def test_broken_files(self):
        for number, text in enumerate(BROKEN):
            self.actions(text, 0, "b%d.sqt" % number)
        self.server.alive()


if __name__ == "__main__":
    feature_case.main()
