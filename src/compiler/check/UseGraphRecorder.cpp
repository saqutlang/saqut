#include "compiler/check/UseGraphRecorder.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

std::string UseGraphRecorder::functionDisplayName(const FunctionInfo &function) {
    if (function.methodOf != nullptr)
        return function.methodOf->name + "." + function.name;
    return function.name;
}

void UseGraphRecorder::beginUseNode(const void *key, const std::string &name) {
    owner_ = key;
    program_.useGraph[key].name = name;
}

void UseGraphRecorder::noteRead(const ModuleValueInfo &value, const SyntaxNode &node,
                                bool isWrite) {
    if (owner_ == nullptr || value.inlined)
        return;
    if (compilerMutation() == 115 && isWrite) // mutation 115: a write is not a use
        return;
    if (compilerMutation() == 100 &&
        !body_.lambdas.empty()) // mutation 100: a lambda's reads are lost
        return;
    program_.useGraph[owner_].reads.push_back({&value, &node, isWrite});
}

void UseGraphRecorder::noteCall(const void *target, const std::string &name) {
    if (owner_ == nullptr || compilerMutation() == 98) // mutation 98: calls are not followed
        return;
    program_.useGraph[owner_].calls.push_back({target, name});
}

void UseGraphRecorder::recordCallTarget(const SyntaxNode &node, FunctionInfo &target) {
    program_.callTargets[&node] = &target;
    noteCall(&target, functionDisplayName(target));
}

// A virtual or interface method may run any method of that name: every one of them is a callee.
void UseGraphRecorder::noteMethodCall(const MethodInfo &method) {
    if (compilerMutation() == 101) // mutation 101: method calls are not followed
        return;
    noteCall(method.function, functionDisplayName(*method.function));
    bool dynamic =
        method.isVirtual || (method.owner != nullptr && method.owner->classInfo != nullptr &&
                             method.owner->classInfo->isInterface);
    if (!dynamic)
        return;
    for (auto &structure : program_.structs) {
        if (structure->classInfo == nullptr)
            continue;
        for (auto &other : structure->classInfo->methods)
            if (other->name == method.name && other->function != method.function)
                noteCall(other->function, functionDisplayName(*other->function));
    }
}

// `new C(...)` runs the constructor and the field defaults of C and of its base classes.
void UseGraphRecorder::noteConstructorCall(const StructInfo &type) {
    for (const StructInfo *current = &type; current != nullptr && current->classInfo != nullptr;
         current = current->classInfo->base) {
        if (current->classInfo->constructor != nullptr)
            noteCall(current->classInfo->constructor,
                     functionDisplayName(*current->classInfo->constructor));
        noteCall(current, current->name + " field defaults");
    }
}

} // namespace saqut::compiler
