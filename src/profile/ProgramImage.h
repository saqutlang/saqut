// The profiled executable as the report needs it: which function an address is in, with the
// functions inlined there (symbol table and DWARF).
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace saqut::profile {

enum class FrameKind : uint8_t {
    User,      // a function the user wrote
    Standard,  // of the standard library
    Runtime,   // of the saQut runtime
    Generated, // made by the compiler (drop functions, the decimal marker)
    Foreign,   // libc, libgcc, libstdc++
};

struct Frame {
    FrameKind kind = FrameKind::Foreign;
    std::string name; // as the user wrote it; runtime: the symbol without its parameters
    std::string file; // user functions only
    unsigned line = 0;
};

class ProgramImage {
  public:
    // `userFiles`: the program's own source files. Null: the executable cannot be read.
    static std::unique_ptr<ProgramImage>
    open(const std::string &path, const std::vector<std::string> &userFiles, std::string &error);
    ~ProgramImage();

    // The functions at `address`, the innermost first; empty outside the executable.
    const std::vector<Frame> &frames(uint64_t address);

    // Whether the instruction before `address` is a call: a word on the stack may be a return
    // address only then.
    bool followsCall(uint64_t address) const;

  private:
    struct Impl;
    explicit ProgramImage(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
    std::map<uint64_t, std::vector<Frame>> cache_;
};

} // namespace saqut::profile
