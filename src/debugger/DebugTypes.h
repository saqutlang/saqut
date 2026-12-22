// Types of variables as DWARF describes them (docs/heavyir-debug.md), copied out of the DWARF of
// the debuggee so that they outlive the parser.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace llvm {
class DWARFDie;
}

namespace saqut::debugger {

struct DebugType;

struct DebugMember {
    std::string name;
    uint64_t offset = 0;
    const DebugType *type = nullptr;
};

struct DebugType {
    enum class Kind { Unknown, Signed, Unsigned, Float, Bool, Pointer, Structure, FlexibleArray };
    Kind kind = Kind::Unknown;
    std::string name; // the DWARF name; pointers: "Point *"
    uint64_t size = 0;
    const DebugType *target = nullptr; // Pointer: null for `void *`
    std::vector<DebugMember> members;  // without the artificial `__rc` and `__desc`
    const DebugMember *member(const std::string &wanted) const;
};

class DebugTypes {
  public:
    // The type a `DW_AT_type` refers to; `object` numbers the DWARF object the die is from.
    const DebugType *of(unsigned object, const llvm::DWARFDie &die);
    // Structure types by their DWARF name (the real class of an object, see `.saqut_debug`).
    const DebugType *named(const std::string &name) const;

  private:
    void fill(unsigned object, DebugType &type, const llvm::DWARFDie &die);
    void fillStructure(unsigned object, DebugType &type, const llvm::DWARFDie &die);

    std::map<std::pair<unsigned, uint64_t>, std::unique_ptr<DebugType>> types_;
    std::map<std::string, const DebugType *> named_;
};

} // namespace saqut::debugger
