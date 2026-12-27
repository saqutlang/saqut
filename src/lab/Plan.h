// What a `saqut lab` compilation measures: the program's saQut functions, numbered, and the runtime
// functions whose calls get their own entry in the call tree (DECISIONS.md K-179).
#pragma once

#include <map>
#include <string>
#include <vector>

namespace saqut::hir {
class Module;
}

namespace saqut::lab {

struct Function {
    std::string name; // as the user wrote it
    std::string file; // the standard library: the module's name
    unsigned line = 0;
    bool user = false;
};

struct Plan {
    std::vector<Function> functions;           // the index is the function's number
    std::map<std::string, unsigned> symbols;   // IR symbol -> number (generic copies share one)
    std::vector<std::string> operations;       // runtime symbols, numbered after the functions
    std::vector<std::string> ownFiles;         // the program's source files, for call sites
    std::vector<std::string> externs;          // C functions, numbered after the operations
    std::string output;                        // report file, absolute; empty: stderr
    std::string findings;                      // lab/Findings.h
    std::string programFolder, compilerFolder; // for the libraries of `extern` blocks
};

// `ownFiles`: the program's own source files.
Plan planOf(const hir::Module &module, const std::vector<std::string> &ownFiles);

// The plan as the program carries it: one "kind\tline\tfile\tname" line for each number.
std::string tableText(const Plan &plan);

} // namespace saqut::lab
