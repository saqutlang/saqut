// What only the standard library (std/*.sqt) may do (DECISIONS.md K-73, K-78): the hidden
// primitives and the functions that are members of a type.
#pragma once

#include "compiler/check/TypeResolver.h"
#include <string>
#include <unordered_map>
#include <vector>

namespace saqut::compiler {

class StandardLibrary : private CheckerPart {
  public:
    StandardLibrary(CheckContext &context, TypeResolver &types)
        : CheckerPart(context), types_(types) {}

    using Members = std::unordered_map<std::string, std::vector<FunctionInfo *>>;
    // std/ functions with a `self` parameter, by member name.
    const Members &members() const { return members_; }

    // Hidden primitives and std members (DECISIONS.md K-73, K-78; check/StandardLibrary.cpp)
    FunctionInfo *findPrimitive(const std::string &name);
    bool declareStandardMember(FunctionInfo &info, const frontend::SyntaxNode &node);
    FunctionInfo *standardMemberFor(Ty receiver, const std::string &name, bool typeName = false);
    std::vector<FunctionInfo *> standardOverloadsFor(Ty receiver, const std::string &name,
                                                     size_t count);

  private:
    FunctionInfo *declareIntrinsic(const std::string &name);
    FunctionInfo *declareRuntimePrimitive(const std::string &name);
    FunctionInfo *declareTestPrimitive(const std::string &name);
    bool fitsReceiver(FunctionInfo &member, Ty receiver);

    Members members_;

    TypeResolver &types_;
};

} // namespace saqut::compiler
