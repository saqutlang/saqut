// Semantic types: interning and helpers (DECISIONS.md L-2, L-7). Composite type nodes live for the
// whole process: a type is a few pointers and the compiler runs one program at a time.
#include "compiler/Types.h"

#include <map>
#include <memory>

namespace saqut::compiler {

namespace {

TyData kScalars[] = {
    {TyKind::Error},  {TyKind::Void},   {TyKind::Bool}, {TyKind::Byte},
    {TyKind::Int},    {TyKind::Uint},   {TyKind::Long}, {TyKind::Ulong},
    {TyKind::Double}, {TyKind::String}, {TyKind::Null},
};

const TyData *scalar(TyKind kind) { return &kScalars[static_cast<int>(kind)]; }

// Every composite node is unique per (kind, element, struct, parameters).
using Key = std::tuple<TyKind, const TyData *, StructInfo *, std::vector<const TyData *>, bool>;

const TyData *intern(TyKind kind, const TyData *element, StructInfo *info,
                     std::vector<const TyData *> parameters = {}, bool shared = false) {
    static std::map<Key, std::unique_ptr<TyData>> table;
    Key key{kind, element, info, parameters, shared};
    auto found = table.find(key);
    if (found != table.end())
        return found->second.get();
    auto data = std::make_unique<TyData>(
        TyData{kind, element, info, std::move(parameters), nullptr, nullptr, shared});
    const TyData *result = data.get();
    table.emplace(std::move(key), std::move(data));
    return result;
}

} // namespace

Ty::Ty() : data_(scalar(TyKind::Error)) {}

const Ty Ty::Error{scalar(TyKind::Error)};
const Ty Ty::Void{scalar(TyKind::Void)};
const Ty Ty::Bool{scalar(TyKind::Bool)};
const Ty Ty::Byte{scalar(TyKind::Byte)};
const Ty Ty::Int{scalar(TyKind::Int)};
const Ty Ty::Uint{scalar(TyKind::Uint)};
const Ty Ty::Long{scalar(TyKind::Long)};
const Ty Ty::Ulong{scalar(TyKind::Ulong)};
const Ty Ty::Double{scalar(TyKind::Double)};
const Ty Ty::String{scalar(TyKind::String)};
const Ty Ty::Null{scalar(TyKind::Null)};

Ty Ty::sharedOf(Ty type) {
    if (type.is(TyKind::Optional))
        return optionalOf(sharedOf(type.element()));
    if (type.isShared() || !isMovableTy(type))
        return type;
    const TyData &data = *type.data_;
    return Ty(intern(data.kind, data.element, data.structInfo, data.parameters, true));
}

Ty Ty::unshared() const {
    switch (kind()) {
    case TyKind::Array:
        return arrayOf(element().unshared());
    case TyKind::Optional:
        return optionalOf(element().unshared());
    case TyKind::Struct:
        if (parameters().empty())
            return isShared() ? structOf(structInfo()) : *this;
        {
            std::vector<Ty> arguments;
            for (Ty argument : parameters())
                arguments.push_back(argument.unshared());
            return structOf(structInfo(), arguments);
        }
    default:
        return *this;
    }
}

Ty Ty::arrayOf(Ty element) { return Ty(intern(TyKind::Array, element.data(), nullptr)); }

Ty Ty::optionalOf(Ty inner) { return Ty(intern(TyKind::Optional, inner.data(), nullptr)); }

Ty Ty::weakOf(Ty target) { return Ty(intern(TyKind::Weak, target.data(), nullptr)); }
Ty Ty::resultOf(Ty success) { return Ty(intern(TyKind::Result, success.data(), nullptr)); }

Ty Ty::structOf(StructInfo *info) { return Ty(intern(TyKind::Struct, nullptr, info)); }

Ty Ty::structOf(StructInfo *info, const std::vector<Ty> &arguments) {
    std::vector<const TyData *> data;
    for (Ty argument : arguments)
        data.push_back(argument.data());
    return Ty(intern(TyKind::Struct, nullptr, info, std::move(data)));
}

Ty Ty::typeParameterOf(TypeParameterInfo *info) {
    static std::map<TypeParameterInfo *, std::unique_ptr<TyData>> table;
    auto &slot = table[info];
    if (!slot) {
        slot = std::make_unique<TyData>(TyData{TyKind::TypeParameter, nullptr, nullptr, {}});
        slot->typeParameter = info;
    }
    return Ty(slot.get());
}

Ty substitute(Ty type, const TypeBindings &bindings) {
    if (bindings.empty())
        return type;
    switch (type.kind()) {
    case TyKind::TypeParameter:
        for (const auto &[parameter, argument] : bindings)
            if (parameter == type.typeParameter())
                return argument;
        return type;
    case TyKind::Array:
        return Ty::arrayOf(substitute(type.element(), bindings));
    case TyKind::Optional:
        return Ty::optionalOf(substitute(type.element(), bindings));
    case TyKind::Result:
        return Ty::resultOf(substitute(type.element(), bindings));
    case TyKind::Weak:
        return Ty::weakOf(substitute(type.element(), bindings));
    case TyKind::Function: {
        std::vector<Ty> parameters;
        for (Ty parameter : type.parameters())
            parameters.push_back(substitute(parameter, bindings));
        return Ty::functionOf(substitute(type.element(), bindings), parameters);
    }
    case TyKind::Struct: {
        if (type.parameters().empty())
            return type;
        std::vector<Ty> arguments;
        for (Ty argument : type.parameters())
            arguments.push_back(substitute(argument, bindings));
        return Ty::structOf(type.structInfo(), arguments);
    }
    default:
        return type;
    }
}

bool containsTypeParameter(Ty type) {
    if (type.is(TyKind::TypeParameter))
        return true;
    if (type.data()->element != nullptr && containsTypeParameter(type.element()))
        return true;
    for (Ty parameter : type.parameters())
        if (containsTypeParameter(parameter))
            return true;
    return false;
}

TypeBindings bindingsOf(Ty structType) {
    TypeBindings bindings;
    if (!structType.is(TyKind::Struct))
        return bindings;
    const auto &parameters = structType.structInfo()->typeParameters;
    std::vector<Ty> arguments = structType.parameters();
    for (size_t i = 0; i < parameters.size() && i < arguments.size(); ++i)
        bindings.push_back({parameters[i], arguments[i]});
    return bindings;
}

Ty Ty::enumOf(EnumInfo *info) {
    static std::map<EnumInfo *, std::unique_ptr<TyData>> table;
    auto &slot = table[info];
    if (!slot)
        slot = std::make_unique<TyData>(TyData{TyKind::Enum, nullptr, nullptr, {}, info});
    return Ty(slot.get());
}

int EnumInfo::memberIndex(const std::string &memberName) const {
    for (size_t i = 0; i < members.size(); ++i)
        if (members[i].name == memberName)
            return static_cast<int>(i);
    return -1;
}

Ty Ty::functionOf(Ty returnType, const std::vector<Ty> &parameters) {
    std::vector<const TyData *> data;
    for (Ty parameter : parameters)
        data.push_back(parameter.data());
    return Ty(intern(TyKind::Function, returnType.data(), nullptr, std::move(data)));
}

std::vector<Ty> Ty::parameters() const {
    std::vector<Ty> result;
    for (const TyData *parameter : data_->parameters)
        result.push_back(Ty(parameter));
    return result;
}

int StructInfo::fieldIndex(const std::string &fieldName) const {
    for (size_t i = 0; i < fields.size(); ++i)
        if (fields[i].name == fieldName)
            return static_cast<int>(i);
    return -1;
}

std::string tyName(Ty type) {
    if (type.isShared())
        return "shared<" + tyName(type.unshared()) + ">";
    switch (type.kind()) {
    case TyKind::Error:
        return "<error>";
    case TyKind::Void:
        return "void";
    case TyKind::Bool:
        return "bool";
    case TyKind::Byte:
        return "byte";
    case TyKind::Int:
        return "int";
    case TyKind::Uint:
        return "uint";
    case TyKind::Long:
        return "long";
    case TyKind::Ulong:
        return "ulong";
    case TyKind::Double:
        return "double";
    case TyKind::String:
        return "string";
    case TyKind::Null:
        return "null";
    case TyKind::Array:
        return tyName(type.element()) + "[]";
    case TyKind::Optional:
        return "opt<" + tyName(type.element()) + ">";
    case TyKind::Result:
        return "Result<" + tyName(type.element()) + ">";
    case TyKind::Weak:
        return "weak<" + tyName(type.element()) + ">";
    case TyKind::Struct: {
        std::string text = type.structInfo()->name;
        if (text == "__Channel")
            text = "channel";
        else if (text == "__Mutex")
            text = "mutex";
        else if (text.rfind("__Atomic_", 0) == 0)
            return "atomic<" + text.substr(9) + ">";
        std::vector<Ty> arguments = type.parameters();
        for (size_t i = 0; i < arguments.size(); ++i)
            text += (i == 0 ? "<" : ", ") + tyName(arguments[i]);
        return arguments.empty() ? text : text + ">";
    }
    case TyKind::TypeParameter:
        return type.typeParameter()->name;
    case TyKind::Enum:
        return type.enumInfo()->name;
    case TyKind::Function: {
        std::string text = tyName(type.element()) + "(";
        std::vector<Ty> parameters = type.parameters();
        for (size_t i = 0; i < parameters.size(); ++i)
            text += (i == 0 ? "" : ", ") + tyName(parameters[i]);
        return text + ")";
    }
    }
    return "<error>";
}

bool isChannelTy(Ty type) {
    return type.is(TyKind::Struct) && type.structInfo()->name == "__Channel";
}

bool isMutexTy(Ty type) { return type.is(TyKind::Struct) && type.structInfo()->name == "__Mutex"; }

bool isHandleTy(Ty type) {
    return isChannelTy(type) || isMutexTy(type) ||
           (type.is(TyKind::Struct) && type.structInfo()->name.rfind("__Atomic_", 0) == 0);
}

bool isMovableTy(Ty type) {
    if (type.is(TyKind::Optional))
        return isMovableTy(type.element());
    return type.is(TyKind::Array) || (type.is(TyKind::Struct) && !isHandleTy(type));
}

bool isIntegerTy(Ty type) {
    TyKind kind = type.kind();
    return kind == TyKind::Byte || kind == TyKind::Int || kind == TyKind::Uint ||
           kind == TyKind::Long || kind == TyKind::Ulong;
}

bool isSignedIntegerTy(Ty type) { return type == Ty::Int || type == Ty::Long; }

bool isNumericTy(Ty type) { return isIntegerTy(type) || type == Ty::Double; }

unsigned bitsOf(Ty type) {
    switch (type.kind()) {
    case TyKind::Byte:
        return 8;
    case TyKind::Int:
    case TyKind::Uint:
        return 32;
    case TyKind::Long:
    case TyKind::Ulong:
    case TyKind::Double:
        return 64;
    default:
        return 0;
    }
}

bool isReferenceTy(Ty type) {
    switch (type.kind()) {
    case TyKind::String:
    case TyKind::Array:
    case TyKind::Struct:
    case TyKind::Result: // its Error is a reference
    case TyKind::Weak:   // the weak box is a counted object
        return true;
    case TyKind::Optional:
        return isReferenceTy(type.element());
    default:
        return false;
    }
}

} // namespace saqut::compiler
