// TypeEmitter: see TypeEmitter.h.
#include "compiler/emit/TypeEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

std::string classSymbol(const StructInfo &info) {
    return "sqt." + info.module->symbolPrefix() + info.name;
}

hir::Type *TypeEmitter::hirType(Ty type) {
    type = context_.concrete(type); // inside a generic body `T` is the current type argument
    switch (type.kind()) {
    case TyKind::Bool:
        return builder_.boolType();
    case TyKind::Byte:
        return builder_.intType(8, false);
    case TyKind::Int:
    case TyKind::Enum: // DECISIONS.md L-7.8: an enum is an int at run time
        return builder_.intType(32, true);
    case TyKind::Uint:
        return builder_.intType(32, false);
    case TyKind::Long:
        return builder_.intType(64, true);
    case TyKind::Ulong:
        return builder_.intType(64, false);
    case TyKind::Double:
        return builder_.floatType(64);
    case TyKind::Decimal:
        return builder_.decimalType();
    case TyKind::String:
        return builder_.stringType();
    case TyKind::Array:
        return builder_.arrayType(hirType(type.element()));
    case TyKind::Optional:
        if (!isNativeOptional(type))
            return optionals_.optionalStruct(type)->type;
        return builder_.optType(hirType(type.element()));
    case TyKind::Struct:
        if (isInterface(type)) // any object that carries the interface's table
            return builder_.anyObjectType(methodTable(*type.structInfo()));
        return structDefinition(type)->type;
    case TyKind::Result:
        return resultStruct(type)->type;
    case TyKind::Weak: // the field-less obj that stands for the runtime's weak box
        return builder_.weakBoxType(hirType(type.element()));
    case TyKind::Function: { // a lambda value: function + environment (DECISIONS.md L-5.8)
        std::vector<hir::Type *> parameters;
        for (Ty parameter : type.parameters())
            parameters.push_back(hirType(parameter));
        return builder_.boundType(hirType(type.element()), parameters);
    }
    default:
        return builder_.voidType();
    }
}

// A user struct is an RC `obj` (a reference type, #315). Declared on first use; the fields are
// added right after, so a field may refer back to the struct itself through opt.
// A generic one gets one definition per set of type arguments (`Pair<int, string>`).
hir::TypeDef *TypeEmitter::structDefinition(Ty type) {
    auto found = structDefinitions_.find(type);
    if (found != structDefinitions_.end())
        return found->second;
    StructInfo *info = type.structInfo();
    std::string prefix = info->module == nullptr ? "" : info->module->symbolPrefix();
    std::string symbol = "sqt." + prefix + info->name;
    if (!type.parameters().empty())
        symbol += ".of." + std::to_string(++counter_);
    hir::TypeDef *definition = builder_.declareObject(symbol);
    if (isHandleTy(type))
        builder_.setAtomicRc(definition);
    builder_.setTypeDebugName(definition, tyName(type));
    builder_.setTypeDebugKind(definition, info->classInfo != nullptr ? "class" : "struct");
    structDefinitions_[type] = definition;
    if (info->classInfo != nullptr && info->classInfo->base != nullptr) // its fields come first
        builder_.setPrefix(definition, structDefinition(Ty::structOf(info->classInfo->base)));
    for (size_t i = 0; i < info->fields.size(); ++i)
        builder_.addField(definition, info->fields[i].name, hirType(fieldType(type, i)));
    return definition;
}

Ty TypeEmitter::fieldType(Ty owner, size_t index) const {
    return substitute(owner.structInfo()->fields[index].type, bindingsOf(owner));
}

// The initial value of a $variable (HeavyIR demands one). A real value is stored at the
// declaration. Strings start as the immortal empty literal, so releasing a not-yet-declared slot
// can never happen and even a stray release would not touch a heap object.
hir::Value *TypeEmitter::zeroValue(Ty type) {
    if (type == Ty::String)
        return builder_.constString("");
    if (type.is(TyKind::Optional))
        return optionals_.optionalNone(type);
    if (type.is(TyKind::Result))
        return builder_.constZero(hirType(type));
    return builder_.constZero(hirType(type));
}

hir::FnTable *TypeEmitter::methodTable(const StructInfo &owner) {
    auto found = tables_.find(&owner);
    if (found != tables_.end())
        return found->second;
    const ClassInfo &details = *owner.classInfo;
    hir::FnTable *table = nullptr;
    if (details.isInterface || !details.newSlots.empty()) {
        table = builder_.declareFunctionTable(classSymbol(owner) +
                                              (details.isInterface ? "" : ".virtual"));
        for (const MethodInfo *method : details.newSlots) {
            std::vector<hir::Type *> parameters;
            for (Ty parameter : method->function->parameters)
                parameters.push_back(hirType(parameter));
            builder_.addSlot(
                table, method->name,
                builder_.functionType(hirType(method->function->returnType), parameters));
        }
    }
    tables_[&owner] = table;
    return table;
}

// The fields of a class as a value struct: what its init function (constructor) returns.
hir::TypeDef *TypeEmitter::fieldsStruct(Ty classType) {
    auto found = fieldStructs_.find(classType);
    if (found != fieldStructs_.end())
        return found->second;
    const StructInfo &type = *classType.structInfo();
    hir::TypeDef *definition =
        builder_.declareStruct(structDefinition(classType)->name + ".fields");
    builder_.setTypeDebugKind(definition, "constructor result");
    fieldStructs_[classType] = definition;
    for (size_t i = 0; i < type.fields.size(); ++i)
        builder_.addField(definition, type.fields[i].name, hirType(fieldType(classType, i)));
    return definition;
}

// A struct the program does not name: a cell, or the box handed to the callback thread.
Ty TypeEmitter::syntheticStruct(const std::vector<std::pair<std::string, Ty>> &fields) {
    std::vector<const void *> key;
    for (const auto &field : fields)
        key.push_back(field.second.data());
    auto found = cellTypes_.find(key);
    if (found != cellTypes_.end())
        return found->second;
    auto info = std::make_unique<StructInfo>();
    info->name = "cell." + std::to_string(cellTypes_.size() + 1);
    for (const auto &field : fields)
        info->fields.push_back({field.first, field.second});
    Ty type = Ty::structOf(info.get());
    syntheticStructs_.push_back(std::move(info));
    cellTypes_.emplace(std::move(key), type);
    return type;
}

hir::TypeDef *TypeEmitter::resultStruct(Ty resultType) {
    auto found = resultStructs_.find(resultType);
    if (found != resultStructs_.end())
        return found->second;
    std::string name = "sqt.result." + tyName(resultType.element());
    for (char &c : name)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.')
            c = '_';
    hir::TypeDef *definition = builder_.declareStruct(name);
    builder_.setTypeDebugName(definition, tyName(resultType));
    resultStructs_[resultType] = definition;
    // `Result<void>` keeps the two-field layout; its `value` stays empty
    Ty value = resultType.element() == Ty::Void ? Ty::Bool : resultType.element();
    builder_.addField(definition, "value", hirType(Ty::optionalOf(value)));
    builder_.addField(definition, "error", hirType(Ty::optionalOf(errorTy())));
    return definition;
}

Ty TypeEmitter::errorTy() const { return Ty::structOf(context_.program.errorStruct); }

} // namespace saqut::compiler::emit
