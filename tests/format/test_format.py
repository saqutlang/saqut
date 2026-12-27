#!/usr/bin/env python3
"""`saqut fmt` and `textDocument/formatting`: the layout rules, the programs that try to break
them, the whole source tree (on a copy) and the safe replacing of files.
usage: python3 test_format.py <path-to-saqut> [unittest args]"""
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "lsp"))
from client import Server, uri_of  # noqa: E402

SAQUT = None
CORPUS = ["pseudo", "std", "examples", "tests"]


def saqut(*arguments, cwd=None):
    return subprocess.run([SAQUT, *map(str, arguments)], capture_output=True, cwd=cwd, timeout=120)


def without_blanks(data):
    return re.sub(rb"\s+", b"", data)


class Folder(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="saqut fmt ")
        self.addCleanup(directory.cleanup)
        self.folder = pathlib.Path(directory.name)

    def write(self, name, content):
        path = self.folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content.encode() if isinstance(content, str) else content)
        return path

    def format(self, content):
        """The formatted text; it must be accepted and stay the same when formatted again."""
        path = self.write("case.sqt", content)
        result = saqut("fmt", path)
        self.assertEqual(result.returncode, 0, result.stderr.decode())
        first = path.read_bytes()
        source = content.encode() if isinstance(content, str) else content
        self.assertEqual(without_blanks(source), without_blanks(first))
        self.assertEqual(saqut("fmt", path).returncode, 0)
        self.assertEqual(path.read_bytes(), first, "fmt(fmt(x)) != fmt(x)")
        return first.decode()


class Layout(Folder):
    def check(self, source, expected):
        self.assertEqual(self.format(source), expected)

    def test_statements_and_blocks(self):
        self.check("int main(){let a:int=1;if(a==1){return a;}else if(a>2){}else{a+=1;}"
                   "for(let i:int=0;i<3;i+=1){continue;}while(true){break;}return 0;}",
                   """int main() {
    let a : int = 1;
    if (a == 1) {
        return a;
    } else if (a > 2) {
    } else {
        a += 1;
    }
    for (let i : int = 0; i < 3; i += 1) {
        continue;
    }
    while (true) {
        break;
    }
    return 0;
}
""")

    def test_generics_comparisons_shift_and_unary(self):
        self.check("T f<T>(a:T){return a;}\nvoid g(){let a:opt<Box<int>>=null;let b:Box<int>= v;\n"
                   "let c=a<b||c>d;let d=x>>2;let e=-x- -y;let h=!!t;let i=(1 as<wrap>byte);\n"
                   "let j=f<int>(1);let k=channel<int>(1);let l=new List<int>();let m=int.create(3);}",
                   """T f<T>(a : T) {
    return a;
}
void g() {
    let a : opt<Box<int>>= null;
    let b : Box<int>= v;
    let c = a < b || c > d;
    let d = x >> 2;
    let e = -x - - y;
    let h = !!t;
    let i = (1 as<wrap> byte);
    let j = f<int>(1);
    let k = channel<int>(1);
    let l = new List<int>();
    let m = int.create(3);
}
""".replace("- - y", "- -y"))

    def test_operators_calls_and_imports(self):
        self.check('import{a,b}from"x.sqt";\nvoid g(){let a=x??-1;let b=f(x)?;sum(...xs);'
                   "send(move a,copy b,out c);let p:P={x=1,y=[1,2]};spawn w(a);lock(m as s){s=1;}}",
                   """import { a, b } from "x.sqt";
void g() {
    let a = x ?? -1;
    let b = f(x)?;
    sum(...xs);
    send(move a, copy b, out c);
    let p : P = {x = 1, y = [1, 2]};
    spawn w(a);
    lock (m as s) {
        s = 1;
    }
}
""")

    def test_one_line_blocks(self):
        self.check("void g(){v.filter(bool(n:int){return n>5;});let a=x catch e{yield 1;};"
                   "let b=y else{yield 2;};let c=if(d){yield 1;}else{yield 2;};\n"
                   "let e=x catch e{print(1);return;};}",
                   """void g() {
    v.filter(bool(n : int) { return n > 5; });
    let a = x catch e { yield 1; };
    let b = y else { yield 2; };
    let c = if (d) { yield 1; } else { yield 2; };
    let e = x catch e {
        print(1);
        return;
    };
}
""")

    def test_switch(self):
        self.check('void g(){switch(n){case 1:print(1);case 2,3: {return;}\ncase "a": yield 1;\n'
                   "case 4:\nyield 2;\ndefault:}}",
                   """void g() {
    switch (n) {
        case 1:
            print(1);
        case 2, 3: { return; }
        case "a": yield 1;
        case 4:
            yield 2;
        default:
    }
}
""")

    def test_declarations(self):
        self.check("enum C{Red,Green}\nenum K{\nA,B=2}\nstruct P{x:int;y:int;}\n"
                   "class D extends E implements F{private{x:int;}D(){super(1);}"
                   "public virtual int f(){return this.x;}}\ninterface F{string s();}\n"
                   'int h(...n:int[]):abc from "runtime";\n'
                   'extern "libz.so.1"{handle H;handle G close(g){gzclose(g);}int f(a:int);}\n'
                   "class U{public Set<T> union(o:Set<T>){return o;}}",
                   """enum C { Red, Green }
enum K {
    A,
    B = 2
}
struct P {
    x : int;
    y : int;
}
class D extends E implements F {
    private {
        x : int;
    }
    D() {
        super(1);
    }
    public virtual int f() {
        return this.x;
    }
}
interface F {
    string s();
}
int h(...n : int[]) : abc from "runtime";
extern "libz.so.1" {
    handle H;
    handle G close(g) { gzclose(g); }
    int f(a : int);
}
class U {
    public Set<T> union(o : Set<T>) {
        return o;
    }
}
""")

    def test_comments_everywhere(self):
        self.check("""//head
/// doc
int main() { // brace
f(a, /* x */ b /* y */);
g(/* e */);
h(a, // first
b);
if (x) {
// nothing
}
// before else
else { /* inside */ }
if (x) {} /* mid */ else {}
/* many
     lines   kept */
}
// end""", """//head
/// doc
int main() { // brace
    f(a, /* x */ b /* y */);
    g(/* e */);
    h(a, // first
      b);
    if (x) {
        // nothing
    }
    // before else
    else { /* inside */
    }
    if (x) {
    } /* mid */ else {
    }
    /* many
     lines   kept */
}
// end
""")

    def test_comments_in_switch_and_behind_a_bracket(self):
        self.check("void g() {\nswitch (n) {\ncase 1:\nf();\n    // of one\ncase 2:\ng();\n"
                   "    // of two\n}\nlet a = [ // head\n1,\n2\n];\n}\n",
                   """void g() {
    switch (n) {
        case 1:
            f();
            // of one
        case 2:
            g();
            // of two
    }
    let a = [ // head
        1,
        2
    ];
}
""")

    def test_blank_lines_and_trailing_comments(self):
        self.check("\n\nint main() {\n\n    a();     // one\n\n\n\n    bb();    // two   \n"
                   "             // more\n\n}\n\n\n",
                   """int main() {
    a();     // one

    bb();    // two
             // more
}
""")

    def test_author_breaks_are_kept_and_aligned(self):
        self.check("void g() {\nlet a = [\n1, 2,\n3,\n];\nlet p : P = {x = 1,\ny = 2};\n"
                   "call(first,\nsecond);\nlet t = one +\ntwo;\nif (a &&\nb) {\nc();\n}\n}\n",
                   """void g() {
    let a = [
        1, 2,
        3,
    ];
    let p : P = {x = 1,
                 y = 2};
    call(first,
         second);
    let t = one +
            two;
    if (a &&
        b) {
        c();
    }
}
""")

    def test_long_lines(self):
        word = "a" * 30
        text = self.format(f"void g() {{\nlet t = {word} + {word} + {word} + {word};\n"
                           f"f({word}, {word}, {word}, {word});\n"
                           f"v.each(void(n : int) {{ total += {word} + {word} + {word}; }});\n}}\n")
        self.assertEqual(text, f"""void g() {{
    let t = {word} + {word} +
            {word} + {word};
    f({word}, {word},
      {word}, {word});
    v.each(void(n : int) {{
        total += {word} + {word} +
                 {word};
    }});
}}
""")

    def test_tokens_that_cannot_be_split(self):
        long = '"' + "x" * 150 + '"'
        self.assertIn(long, self.format(f"void g() {{ let s = {long}; }}\n"))
        self.assertIn("// " + "c" * 150, self.format("// " + "c" * 150 + "\n"))

    def test_strings_keep_their_braces_and_blanks(self):
        self.assertIn('"  {{ a  }}  "', self.format('void g() { print("  {{ a  }}  "); }\n'))

    def test_edges(self):
        self.assertEqual(self.format(""), "")
        self.assertEqual(self.format("   \n\t\n"), "")
        self.assertEqual(self.format("// only\n\n\n// comments"), "// only\n\n// comments\n")
        self.assertEqual(self.format("\ufeffint main(){}"), "\ufeffint main() {\n}\n")
        self.assertEqual(self.format("int main() {\r\n\treturn 0;\r\n}\r\n"),
                         "int main() {\n    return 0;\n}\n")
        deep = "int main() {" + "if (a) {" * 60 + "}" * 60 + "}"
        self.assertIn("\n" + " " * 240 + "if (a) {", self.format(deep))


class Files(Folder):
    messy = "int main(){return 0;}\n"
    clean = "int main() {\n    return 0;\n}\n"

    def test_broken_files_are_left_alone(self):
        for name, content in [("syntax.sqt", b"int main( {"), ("utf8.sqt", b"// \xff\nint a(){}"),
                              ("nul.sqt", b"int main(){}\0"), ("open.sqt", b"/* never"),
                              ("deep.sqt", b"int main(){" + b"(" * 5000 + b"}")]:
            path = self.write(name, content)
            result = saqut("fmt", path)
            self.assertEqual(result.returncode, 2, name)
            self.assertIn(name.encode() + b":", result.stderr)
            self.assertEqual(path.read_bytes(), content)

    def test_type_errors_and_missing_imports_are_no_obstacle(self):
        self.assertIn("return x;", self.format('import{x}from"gone.sqt";\nint f(){return x;}\n'))

    def test_folder_skips_links_and_hidden_folders(self):
        outside = self.write("outside/o.sqt", self.messy)
        inner = self.write("tree/a/b/c.sqt", self.messy)
        hidden = self.write("tree/.hidden/h.sqt", self.messy)
        other = self.write("tree/a/notes.txt", self.messy)
        broken = self.write("tree/broken.sqt", "int (")
        (self.folder / "tree" / "link").symlink_to(self.folder / "outside")
        (self.folder / "tree" / "file.sqt").symlink_to(outside)
        result = saqut("fmt", self.folder / "tree")
        self.assertEqual(result.returncode, 2)
        self.assertEqual(inner.read_text(), self.clean)
        for untouched in [outside, hidden, other]:
            self.assertEqual(untouched.read_text(), self.messy, untouched)
        self.assertEqual(broken.read_text(), "int (")

    def test_check_changes_nothing(self):
        messy = self.write("t/messy.sqt", self.messy)
        self.write("t/clean.sqt", self.clean)
        result = saqut("fmt", "--check", self.folder / "t")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.decode(), f"{messy}\n")
        self.assertEqual(messy.read_text(), self.messy)
        self.assertEqual(saqut("fmt", self.folder / "t" / "clean.sqt", "--check").returncode, 0)

    def test_unchanged_file_is_not_touched(self):
        path = self.write("a.sqt", self.clean)
        os.utime(path, ns=(10**18, 10**18))
        inode = path.stat().st_ino
        self.assertEqual(saqut("fmt", path).returncode, 0)
        self.assertEqual((path.stat().st_mtime_ns, path.stat().st_ino), (10**18, inode))

    def test_permissions_and_links_are_kept(self):
        target = self.write("real.sqt", self.messy)
        target.chmod(0o751)
        link = self.folder / "link.sqt"
        link.symlink_to(target)
        self.assertEqual(saqut("fmt", link).returncode, 0)
        self.assertTrue(link.is_symlink())
        self.assertEqual(target.read_text(), self.clean)
        self.assertEqual(target.stat().st_mode & 0o7777, 0o751)
        self.assertEqual(sorted(p.name for p in self.folder.iterdir()), ["link.sqt", "real.sqt"])

    @unittest.skipIf(os.geteuid() == 0, "root may write everything")
    def test_write_protected(self):
        path = self.write("a.sqt", self.messy)
        path.chmod(0o444)
        result = saqut("fmt", path)
        self.assertEqual(result.returncode, 2)
        self.assertIn(b"cannot write", result.stderr)
        self.assertEqual(path.read_text(), self.messy)

    def test_command_line(self):
        self.assertEqual(saqut("fmt", self.folder / "missing.sqt").returncode, 2)
        self.assertEqual(saqut("run", self.write("a.sqt", self.clean), "--check").returncode, 2)
        self.assertEqual(saqut("fmt", self.write("a.hir", ""), "--check").returncode, 2)


class SourceTree(Folder):
    def test_every_file_keeps_its_text_and_settles(self):
        sources = [p for top in CORPUS for p in (ROOT / top).rglob("*.sqt")]
        self.assertGreater(len(sources), 200)
        for source in sources:
            target = self.folder / source.relative_to(ROOT)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, target)
        first = saqut("fmt", self.folder)
        self.assertNotIn(b"bug in saqut", first.stderr)
        for source in sources:
            formatted = (self.folder / source.relative_to(ROOT)).read_bytes()
            self.assertEqual(without_blanks(source.read_bytes()), without_blanks(formatted), source)
        again = saqut("fmt", "--check", self.folder)
        self.assertEqual(again.stdout, b"", "fmt(fmt(x)) != fmt(x)")
        # the example of the style is (all but) its own formatting
        for source in (ROOT / "pseudo").rglob("*.sqt"):
            formatted = (self.folder / source.relative_to(ROOT)).read_bytes()
            self.assertEqual(formatted, source.read_bytes(), source)

    def test_generated_code_is_the_same(self):
        """About 20 programs, their indentation removed and formatted again: the same code."""
        programs = []
        for source in sorted((ROOT / "pseudo").rglob("*.sqt")) + sorted(
                (ROOT / "examples").glob("*.sqt")):
            if b'from "./' not in source.read_bytes() and b".sqt\"" not in source.read_bytes():
                programs.append(source)

        def code(path):
            result = saqut("ir", path.name, cwd=path.parent)
            # line numbers are constants of the code: every number is blanked
            return result.returncode, re.sub(rb"\d+", b"N", result.stdout)

        def compare(item):
            index, source = item
            original = self.write(f"{index}/before/p.sqt", source.read_bytes())
            flat = re.sub(rb"(?m)^[ \t]+", b"", source.read_bytes())
            after = self.write(f"{index}/after/p.sqt", flat)
            before = code(original)
            if before[0] != 0:
                return 0
            self.assertEqual(saqut("fmt", after).returncode, 0, source)
            self.assertEqual(code(after), before, source)
            return 1

        with ThreadPoolExecutor(os.cpu_count()) as pool:
            compared = sum(pool.map(compare, enumerate(programs[::3])))
        self.assertGreaterEqual(compared, 20)


class Editor(Folder):
    def format_document(self, server, uri):
        return server.request("textDocument/formatting",
                              {"textDocument": {"uri": uri},
                               "options": {"tabSize": 2, "insertSpaces": False}})

    def test_format_document(self):
        server = Server(SAQUT)
        self.addCleanup(server.stop)
        uri = uri_of(self.write("a.sqt", "int main(){}"))  # the unsaved text counts
        server.open(uri, 'int main(){print("ığ😀");}')
        edits = self.format_document(server, uri)["result"]
        self.assertEqual(edits, [{
            "range": {"start": {"line": 0, "character": 0}, "end": {"line": 0, "character": 26}},
            "newText": 'int main() {\n    print("ığ😀");\n}\n'}])
        server.change(uri, 2, {"text": "int main() {\n}\n"})
        self.assertEqual(self.format_document(server, uri)["result"], [])
        server.change(uri, 3, {"text": "int main( {"})
        self.assertIsNone(self.format_document(server, uri)["result"])
        self.assertIsNone(self.format_document(server, uri_of(self.folder / "no.sqt"))["result"])


if __name__ == "__main__":
    SAQUT = str(pathlib.Path(sys.argv.pop(1)).resolve())
    unittest.main()
