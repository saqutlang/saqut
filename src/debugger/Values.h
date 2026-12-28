// Turning memory of the debuggee into the values the editor shows. Nothing read is trusted: every
// pointer is read with bounds, a broken one gives a text, and structures are only followed one
// level for a summary (children are fetched on demand, so cycles cannot recurse).
#pragma once

#include "debugger/Debuggee.h"
#include "debugger/Debugger.h"
#include "debugger/SourceIndex.h"
#include "debugger/Symbols.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace saqut::debugger {

// Where a value is and what it is: `type` is DWARF's (null: a runtime slot), `written` the type as
// the source has it (empty: unknown).
struct ValueSource {
    uint64_t address = 0;
    const DebugType *type = nullptr;
    std::string written;
};

class Values {
  public:
    Values(const TracedProcess &process, const Symbols &symbols, const SourceIndex &sources,
           const DebuggeeInformation &information)
        : process_(process), symbols_(symbols), sources_(sources), information_(information) {}

    // A value stored at `source.address`.
    Variable describe(const std::string &name, const ValueSource &source);
    std::vector<Variable> children(uint64_t reference, uint64_t first, uint64_t count);
    // `.length` of the array or string `of`, as the language counts it; nothing: unreadable.
    std::optional<Variable> length(const Variable &of) const;
    // True when the pointer stored there is null (a moved or not yet assigned reference).
    bool isNullPointer(const ValueSource &source) const;
    void clear() { references_.clear(); }

  private:
    enum class Kind { Members, Elements, MutexValue };
    struct Reference {
        Kind kind;
        uint64_t address;      // the object, or the storage of a value struct
        const DebugType *type; // Members: the structure; Elements: the element
        std::string written;   // the written type of the whole value
    };
    struct Text {
        std::string value;
        uint64_t children = 0, indexed = 0;
        uint64_t object = 0; // of an array or a string
        bool isString = false;
    };

    Text render(const ValueSource &source, int depth);
    Text renderScalar(const ValueSource &source);
    Text renderPointer(const ValueSource &source, int depth);
    Text renderStructure(const ValueSource &source, int depth);
    Text renderObject(uint64_t object, const DebugType *declared, const std::string &written,
                      int depth);
    Text renderString(uint64_t object, size_t limit);
    Text renderArray(uint64_t object, const DebugType &type, const std::string &written);
    Text renderHandle(uint64_t object, uint64_t descriptor, const std::string &written, int depth);
    Text renderDecimal(uint64_t address);
    Text renderTrail(uint64_t object); // the `stack` of an Error: what `e.stack` answers
    Text renderSlot(uint64_t address, const std::string &written, int depth);
    std::string summary(uint64_t address, const DebugType &type, const std::string &written,
                        int depth);
    uint64_t reference(Kind kind, uint64_t address, const DebugType *type, std::string written);

    const TracedProcess &process_;
    const Symbols &symbols_;
    const SourceIndex &sources_;
    const DebuggeeInformation &information_;
    std::vector<Reference> references_;
};

// The DWARF type name in saQut spelling: `saqut::array<i32> *` -> `int[]`.
std::string writtenTypeName(const std::string &dwarfName);

} // namespace saqut::debugger
