// What the engine knows about the generated code: the ELF objects the JIT registered through the
// GDB JIT interface (read from the debuggee's memory, parsed with LLVM's DWARF reader) and the
// `.saqut_debug` section (docs/heavyir-debug.md).
#pragma once

#include "debugger/DebugTypes.h"
#include "debugger/SourceIndex.h"
#include "debugger/TracedProcess.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace llvm {
class DWARFDie;
class DWARFContext;
} // namespace llvm

namespace saqut::debugger {

struct LineRow {
    uint64_t address = 0;
    unsigned line = 0; // 0: code without a line
    unsigned column = 0;
    unsigned file = 0; // Symbols::path
    bool statement = false;
};

struct LocalVariable {
    std::string name;
    const DebugType *type = nullptr;
    int64_t frameOffset = 0; // from the frame base (rbp)
    unsigned line = 0;       // of the declaration
    bool parameter = false;
};

struct Function {
    std::string name;    // as shown: "main", "Point.move", "spawn worker"
    std::string linkage; // the symbol
    uint64_t low = 0, high = 0;
    uint64_t body = 0; // the first address after the prologue
    unsigned file = 0; // Symbols::path
    unsigned line = 0; // of the declaration
    bool standard = false;
    std::vector<LineRow> rows; // by address
    std::vector<LocalVariable> variables;

    // The row that covers `address` and has a line; null: none.
    const LineRow *rowAt(uint64_t address) const;
    unsigned lastLine() const;
};

class Symbols {
  public:
    Symbols();
    ~Symbols();

    // Reads every registered object; `descriptor` is __jit_debug_descriptor in the debuggee.
    bool load(const TracedProcess &process, uint64_t descriptor, std::string &error);
    // Takes the declaration lines of the user's functions from the source.
    void resolveDeclarations(const SourceIndex &sources);
    const Function *functionAt(uint64_t address) const;
    // The name of the function that starts at `address`, also of one without source lines (the
    // entry of a `spawn`).
    std::string nameAt(uint64_t address) const;
    const std::vector<std::unique_ptr<Function>> &functions() const { return functions_; }
    const std::string &path(unsigned file) const { return paths_[file]; }
    const DebugTypes &types() const { return types_; }
    // The DWARF name of the heap type whose descriptor is at `descriptor`; empty: unknown.
    std::string typeNameOfDescriptor(uint64_t descriptor) const;

  private:
    struct Object;
    bool loadObject(const TracedProcess &process, uint64_t address, uint64_t size,
                    std::string &error);
    void loadUnit(unsigned object, llvm::DWARFContext &context, unsigned unit);
    void loadFunction(unsigned object, const llvm::DWARFDie &die, const std::vector<LineRow> &rows);
    void loadSection(const TracedProcess &process, uint64_t address);
    unsigned fileNumber(const std::string &path);

    std::vector<std::unique_ptr<Object>> objects_;
    std::vector<std::unique_ptr<Function>> functions_; // by `low`
    std::vector<std::string> paths_;
    std::map<uint64_t, std::string> names_; // functions without lines
    std::vector<std::pair<uint64_t, std::string>> descriptors_;
    DebugTypes types_;
};

} // namespace saqut::debugger
