// The ownership rule of the thread boundary (DECISIONS.md K-120/18, 24): "you cannot give away what
// you do not own". A function owns a primitive, and a struct or array that it made itself (a
// literal, `copy`), took from a channel or got back from a call. A struct or array that came from
// a parameter, a field, an element or another variable is borrowed. `send` / `spawn` of an owned
// local moves it: any later use on any path is an error. The analysis looks at one function body
// only; aliases it cannot see are caught at run time (rt_transfer_check).
#include "compiler/Ownership.h"

#include "compiler/CompilerMutation.h"
#include "compiler/Liveness.h"
#include "compiler/OwnershipWalker.h"

#include <algorithm>
#include <string>
#include <vector>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

void checkOwnership(TypedProgram &program, frontend::DiagnosticSink &sink) {
    if (program.sendCalls.empty() && program.spawns.empty() && program.locks.empty() && program.callbacks.empty())
        return; // a program without threads pays nothing
    ownership::Walker walker(program, sink);
    for (auto &info : program.functions)
        if (!info->module->isStandard && info->node != nullptr) {
            walker.function(*info);
            recordLiveness(program, *info->node->children[2]);
        }
    for (auto &info : program.methods)
        if (!info->module->isStandard && info->node->children[2]->kind == NodeKind::Block) {
            walker.function(*info);
            recordLiveness(program, *info->node->children[2]);
        }
}

} // namespace saqut::compiler
