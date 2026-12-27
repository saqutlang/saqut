// The declarations of types: structs, enums, classes and interfaces, their fields and methods.
// Names are declared first and members resolved later, so a member may name a later type.
#pragma once

#include "compiler/check/TypeResolver.h"

namespace saqut::compiler {

class TypeDeclarer : private CheckerPart {
  public:
    using ClassMembers = std::vector<std::pair<const frontend::SyntaxNode *, std::string>>;
    // The members of a class in source order, a group's members with the group's access level.
    static void collectMembers(const frontend::SyntaxNode &node, std::string_view access,
                               ClassMembers &out);

    TypeDeclarer(CheckContext &context, TypeResolver &types)
        : CheckerPart(context), types_(types) {}

    void declareErrorType();
    void declareStruct(const frontend::SyntaxNode &node);
    void declareEnum(const frontend::SyntaxNode &node);
    void declareClass(const frontend::SyntaxNode &node);
    void resolveStructFields(StructInfo &info);
    void resolveClass(StructInfo &info);
    void checkStructCycles();

  private:
    void resolveClassHeader(StructInfo &info);
    void declareClassField(StructInfo &info, const frontend::SyntaxNode &field,
                           const std::string &access);
    FunctionInfo *methodFunction(StructInfo &info, const frontend::SyntaxNode &member);
    void declareMethod(StructInfo &info, const frontend::SyntaxNode &member,
                       const std::string &access);
    void placeMethodSlot(StructInfo &info, MethodInfo &method);
    void checkClassContracts(StructInfo &info);

    TypeResolver &types_;
};

} // namespace saqut::compiler
