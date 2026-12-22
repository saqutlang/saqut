// Unwinding and naming the frames of compiled C++ code in the debuggee (the runtime, libc): the
// call frame information (.eh_frame) and the symbol table of each mapped ELF file. Generated code
// needs none of this: it keeps frame pointers.
#pragma once

#include "debugger/ArchX86.h"
#include "debugger/TracedProcess.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace saqut::debugger {

class NativeFrames {
  public:
    NativeFrames();
    ~NativeFrames();

    // Changes `registers` into those of the caller. `address` is the instruction the frame is at.
    bool unwind(const TracedProcess &process, uint64_t address, Registers &registers);
    std::string symbolAt(const TracedProcess &process, uint64_t address);

  private:
    struct Module;
    struct Mapping {
        uint64_t low, high, offset;
        std::string path;
    };
    void readMappings(const TracedProcess &process);
    Module *moduleAt(uint64_t address, uint64_t &bias);

    std::vector<Mapping> mappings_;
    std::map<std::string, std::unique_ptr<Module>> modules_;
};

} // namespace saqut::debugger
