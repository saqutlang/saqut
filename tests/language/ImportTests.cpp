// `import` statements: the paths between the quotes (over real directories), the names between the
// braces, and going to the imported file.
#include "Cases.h"

#include "driver/ModuleLoader.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace saqut::language::testing {

namespace {

namespace fs = std::filesystem;

// helper.sqt, geo/shapes.sqt, geo/deep/x.sqt and what must not be listed.
struct Tree {
    fs::path root;
    Tree() {
        root = fs::temp_directory_path() / ("saqut-imports-" + std::to_string(getpid()));
        fs::remove_all(root);
        fs::create_directories(root / "geo" / "deep");
        fs::create_directories(root / ".git");
        fs::create_directories(root / "node_modules");
        write("main.sqt", "");
        write("helper.sqt", "export int help() { return 1; }\n");
        write("geo/shapes.sqt", "export int area() { return 2; }\n");
        write("geo/deep/x.sqt", "export int deep() { return 1; }\n");
        write(".hidden.sqt", "");
        write("notes.txt", "");
        fs::create_directory_symlink("loop", root / "loop");
    }
    ~Tree() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
    void write(const std::string &name, const std::string &text) {
        std::ofstream(root / name) << text;
    }
};

// `marked`: the unsaved text of `entry` with `|` at the cursor.
struct Opened {
    std::unique_ptr<Analysis> analysis;
    const frontend::SourceFile *file = nullptr;
    size_t offset = 0;
};

Opened open(const std::string &entry, std::string marked) {
    Opened result;
    result.offset = marked.find('|');
    marked.erase(result.offset, 1);
    auto reader = [entry, marked](const std::string &path,
                                  std::string &error) -> std::optional<std::string> {
        if (path == entry)
            return marked;
        return driver::readSourceFromDisk(path, error);
    };
    result.analysis = Analysis::analyze(entry, reader);
    result.file = result.analysis->file(entry);
    return result;
}

// The list opened by a typed `"`: empty outside an import path.
std::vector<Completion> paths(const Tree &tree, const std::string &marked,
                              const std::string &entry = "main.sqt") {
    Opened o = open((tree.root / entry).string(), marked);
    return o.analysis->completionsAt(*o.file, o.offset, '"');
}

bool has(const std::vector<Completion> &list, const std::string &name) {
    for (const Completion &item : list)
        if (item.name == name)
            return true;
    return false;
}

size_t countFiles(const std::vector<Completion> &list) {
    size_t count = 0;
    for (const Completion &item : list)
        count += item.kind == SymbolKind::File || item.kind == SymbolKind::Folder;
    return count;
}

std::string line(const std::string &path) { return "import { a } from \"" + path + "\";\n"; }

void standardAndLocal(const Tree &tree) {
    for (const std::string &text : {line("|"), std::string("import { a } from \"|"),
                                    std::string("import { a } from \"|\nint main() {}\n")}) {
        auto list = paths(tree, text);
        CHECK(has(list, "fs") && has(list, "math") && has(list, "path") && has(list, "stdin") &&
              has(list, "process") && has(list, "utf8"));
        // `fromCodePoint` and `range` are imported; the other two have nothing to import
        CHECK(has(list, "string") && has(list, "array"));
        CHECK(!has(list, "channel") && !has(list, "sync"));
        CHECK(has(list, "helper.sqt") && has(list, "geo/") && has(list, "node_modules/"));
        CHECK(!has(list, "main.sqt") && !has(list, ".hidden.sqt") && !has(list, ".git/") &&
              !has(list, "notes.txt") && !has(list, "loop/") && !has(list, "loop"));
    }
    auto list = paths(tree, line("|"));
    for (const Completion &item : list)
        CHECK_EQ(item.retrigger, item.kind == SymbolKind::Folder);
}

void directories(const Tree &tree) {
    auto here = paths(tree, line("./|"));
    CHECK(has(here, "helper.sqt") && has(here, "geo/") && !has(here, "fs"));
    auto geo = paths(tree, line("geo/|"));
    CHECK(has(geo, "shapes.sqt") && has(geo, "deep/") && countFiles(geo) == 2 && !has(geo, "fs"));
    CHECK(has(paths(tree, "import { a } from \"geo/deep/|"), "x.sqt"));
    auto up = paths(tree, line("../|"), "geo/shapes.sqt");
    CHECK(has(up, "helper.sqt") && has(up, "geo/"));
    auto own = paths(tree, line("|"), "geo/shapes.sqt");
    CHECK(has(own, "deep/") && !has(own, "shapes.sqt"));
    auto self = paths(tree, line("../geo/|"), "geo/shapes.sqt");
    CHECK(has(self, "deep/") && !has(self, "shapes.sqt"));
    CHECK(countFiles(paths(tree, line("nowhere/|"))) == 0);
    CHECK(countFiles(paths(tree, line("loop/|"))) == 0);
    CHECK(countFiles(paths(tree, line("/|"))) == 0);
    // no directory yet: an unsaved buffer only gets the standard modules
    auto untitled = paths(tree, line("../|"), "missing/1.sqt");
    CHECK(untitled.empty());
    auto fresh = paths(tree, line("|"), "missing/1.sqt");
    CHECK(has(fresh, "fs") && countFiles(fresh) == 0);
}

// What a chosen item leaves in the line.
std::string chosen(const Tree &tree, const std::string &marked, const std::string &name) {
    Opened o = open((tree.root / "main.sqt").string(), marked);
    auto list = o.analysis->completionsAt(*o.file, o.offset);
    for (const Completion &item : list)
        if (item.name == name && item.replace) {
            std::string text(o.file->text());
            CHECK(item.replace->begin <= o.offset && o.offset <= item.replace->end);
            return text.replace(item.replace->begin, item.replace->end - item.replace->begin, name);
        }
    return "not offered";
}

void replacing(const Tree &tree) {
    CHECK_EQ(chosen(tree, line("hel|"), "helper.sqt"), line("helper.sqt"));
    CHECK_EQ(chosen(tree, line("hel|per.sqt"), "helper.sqt"), line("helper.sqt"));
    CHECK_EQ(chosen(tree, line("geo/sha|pes.sqt"), "shapes.sqt"), line("geo/shapes.sqt"));
    CHECK_EQ(chosen(tree, line("ge|o/shapes.sqt"), "geo/"), line("geo/shapes.sqt"));
    CHECK_EQ(chosen(tree, line("|"), "geo/"), line("geo/"));
    CHECK_EQ(chosen(tree, "import { a } from \"ge|;\n", "geo/"), "import { a } from \"geo/;\n");
}

void notPaths(const Tree &tree) {
    for (const char *text :
         {"int main() { print(\"|\"); return 0; }", "int main() { print(\"a/|", "// from \"|",
          "import { a } from \"x.sqt\"|;", "import { a } from |\"x.sqt\";",
          "int main() { let from_ : int = 1; print(\"from |\"); return 0; }"})
        CHECK(paths(tree, text).empty());
}

void largeDirectory(Tree &tree) {
    fs::create_directory(tree.root / "many");
    for (int i = 0; i < 6000; ++i)
        tree.write("many/f" + std::to_string(i) + ".sqt", "");
    size_t count = countFiles(paths(tree, line("many/|")));
    CHECK(count > 1000 && count <= 5000);
}

void unreadableDirectory(Tree &tree) {
    fs::create_directory(tree.root / "closed");
    fs::permissions(tree.root / "closed", fs::perms::none);
    auto list = paths(tree, line("closed/|"));
    CHECK(getuid() == 0 || countFiles(list) == 0);
    CHECK(has(paths(tree, line("|")), "helper.sqt"));
    fs::permissions(tree.root / "closed", fs::perms::owner_all);
}

std::vector<Completion> names(const std::string &marked) {
    std::string text = marked;
    size_t at = text.find('|');
    text.replace(at, 1, "$1");
    Case c =
        load({{"main.sqt", text},
              {"lib.sqt", "export int shown() { return 1; }\nexport int other() { return 2; }\n"
                          "export class Box { public Box() {} }\nexport struct S { x : int; }\n"}});
    return c.analysis->completionsAt(c.file(), c.at(1));
}

void importStatements() {
    auto second = names("import { shown, | } from \"lib.sqt\";");
    CHECK(has(second, "other") && !has(second, "shown"));
    auto renamed = names("import { shown as a, | } from \"lib.sqt\";");
    CHECK(has(renamed, "other") && !has(renamed, "shown"));
    auto typed = names("import { Box, ot| } from \"lib.sqt\";");
    CHECK(has(typed, "other") && has(typed, "S") && !has(typed, "Box"));
    auto std = names("import { | } from \"fs\";");
    CHECK(has(std, "readFile") && !has(std, "fsRead"));
    for (const char *text :
         {"import { a| } from \"nope.sqt\";", "import { a| } from \"./lib\";", "import { | }",
          "import { |", "import { shown as | } from \"lib.sqt\";", "import |",
          "import { shown } from |", "import { shown | } from \"lib.sqt\";",
          "import { shown, other, Box, S, | } from \"lib.sqt\";"})
        CHECK(names(text).empty());
    for (const char *text : {"import { shown } |", "import { shown } fr| \"lib.sqt\";"}) {
        auto list = names(text);
        CHECK(list.size() == 1 && has(list, "from"));
    }
    // the statements after an import are not part of it
    CHECK(has(names("import { shown } from \"lib.sqt\";\n|"), "shown"));
    CHECK(has(names("import { shown } from \"lib.sqt\"\nint main() { sho| }"), "shown"));
}

void otherPlaces() {
    CHECK(names("int main() { print(\"a.|").empty());
    CHECK(names("int main() { print(\"|\nreturn 0; }").empty());
    auto made = names("import { Box, S } from \"lib.sqt\";\nint main() { let b = new | }");
    CHECK(has(made, "Box") && has(made, "channel") && !has(made, "S") && !has(made, "int"));
    Case c = load({{"main.sqt", "int main() { let n : int = 4 /$1; return 0; }"}});
    CHECK(c.analysis->completionsAt(c.file(), c.at(1), '/').empty());
    CHECK(!c.analysis->completionsAt(c.file(), c.at(1)).empty());
    // `super` only calls the base constructor: there are no members to reach through it
    CHECK(names("class A { public int f() { return 1; } }\n"
                "class B extends A { public int g() { super.| } }\n")
              .empty());
}

void toImportedFile(const Tree &tree) {
    Opened o =
        open((tree.root / "main.sqt").string(), "import { area } from \"geo/sh|apes.sqt\";\n");
    auto definition = o.analysis->definitionAt(*o.file, o.offset);
    CHECK(definition && definition->name.file->name() == (tree.root / "geo/shapes.sqt").string() &&
          !definition->name.isStandard && definition->name.span.begin == 0);
    auto hover = o.analysis->hoverAt(*o.file, o.offset);
    CHECK(hover && hover->signature == "module \"geo/shapes.sqt\"");
    Opened std = open((tree.root / "main.sqt").string(), "import { readFile } from \"f|s\";\n");
    auto embedded = std.analysis->definitionAt(*std.file, std.offset);
    CHECK(embedded && embedded->name.isStandard && embedded->name.file->name() == "std/fs.sqt");
    Opened gone = open((tree.root / "main.sqt").string(), "import { a } from \"no|.sqt\";\n");
    CHECK(!gone.analysis->definitionAt(*gone.file, gone.offset));
}

} // namespace

void testImports() {
    Tree tree;
    standardAndLocal(tree);
    directories(tree);
    replacing(tree);
    notPaths(tree);
    largeDirectory(tree);
    unreadableDirectory(tree);
    importStatements();
    otherPlaces();
    toImportedFile(tree);
}

} // namespace saqut::language::testing
