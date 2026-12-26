// What the source says and DWARF does not: the written type of a variable or field (an enum is an
// int at run time, a moved value is a null pointer) and where a variable's scope ends. The
// program's files are parsed with the frontend's parser.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>

namespace saqut::debugger {

struct Declaration {
    std::string type;      // as written
    unsigned scopeEnd = 0; // the last line of the block that declares it
    bool parameter = false;
    bool initialized = true; // written with `= value` (or filled by a loop, a parameter)
};

class SourceIndex {
  public:
    SourceIndex(); // knows the built-in `Error` and `ErrorType`, which no file declares
    // `key` is the path as the debug information names it, `file` where to read it.
    void load(const std::string &key, const std::string &file);
    const Declaration *variable(const std::string &key, unsigned line,
                                const std::string &name) const;
    // True when `name` is given away (`send`, `spawn`, `move`) on a line of the range.
    bool movedBetween(const std::string &key, const std::string &name, unsigned first,
                      unsigned last) const;
    // The first line of the innermost function or lambda that holds the lines; 0: none.
    unsigned functionLine(const std::string &key, unsigned first, unsigned last) const;
    // Empty: unknown. Fields of base classes are included.
    std::string fieldType(const std::string &type, const std::string &field) const;
    bool isEnum(const std::string &type) const { return enums_.count(type) != 0; }
    std::optional<std::string> enumMember(const std::string &type, int64_t value) const;

  private:
    friend class SourceWalker;
    struct Aggregate {
        std::string base;
        std::set<std::string> parameters; // generic: fields of these types are not known
        std::map<std::string, std::string> fields;
    };

    std::map<std::tuple<std::string, unsigned, std::string>, Declaration> variables_;
    std::multimap<std::pair<std::string, std::string>, unsigned> moves_; // name -> line
    std::map<std::string, Aggregate> aggregates_;
    std::multimap<std::pair<std::string, unsigned>, unsigned> functions_; // start -> end line
    std::map<std::string, std::map<int64_t, std::string>> enums_;
};

} // namespace saqut::debugger
