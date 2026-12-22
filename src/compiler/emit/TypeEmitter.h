// The HIR form of language types: HIR types, struct/class definitions, function tables and
// the structs the program does not name. Declarations are made on first use and cached.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class OptionalEmitter;

class TypeEmitter {
  public:
    TypeEmitter(EmitterContext &context, OptionalEmitter &optionals)
        : context_(context), builder_(context.builder), counter_(context.counter),
          optionals_(optionals) {}
    hir::Type *hirType(Ty type);
    hir::TypeDef *structDefinition(Ty type);    // a struct or class type (with its type arguments)
    Ty fieldType(Ty owner, size_t index) const; // a field's type in a (generic) struct/class type
    hir::Value *zeroValue(Ty type);
    hir::FnTable *methodTable(const StructInfo &owner); // null: the class adds no virtual slot
    hir::TypeDef *fieldsStruct(Ty classType);
    Ty syntheticStruct(const std::vector<std::pair<std::string, Ty>> &fields);

    hir::TypeDef *resultStruct(Ty resultType);
    Ty errorTy() const;

  private:
    EmitterContext &context_;
    hir::Builder &builder_;
    unsigned &counter_;
    OptionalEmitter &optionals_;
    std::unordered_map<Ty, hir::TypeDef *> structDefinitions_;
    std::unordered_map<const StructInfo *, hir::FnTable *> tables_;
    std::unordered_map<Ty, hir::TypeDef *> fieldStructs_;
    std::map<std::vector<const void *>, Ty> cellTypes_;
    std::vector<std::unique_ptr<StructInfo>> syntheticStructs_;
    std::unordered_map<Ty, hir::TypeDef *> resultStructs_; // Result<T>
};

} // namespace saqut::compiler::emit
