// HirEmitter: the order in which a module is emitted (see HirEmitter.h).
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

// The lowering binds an instruction result only when it has a name (or a $variable destination), so
// every value-producing instruction the emitter left unnamed gets a block-local name here.
static void nameTemporaries(hir::Module &module) {
    for (const auto &function : module.functions()) {
        unsigned next = 0;
        for (const auto &block : function->blocks)
            for (const auto &instruction : block->insts)
                if (!instruction->type->isVoid() && instruction->name.empty() &&
                    instruction->dest == nullptr)
                    instruction->name = "t" + std::to_string(++next);
    }
}

HirEmitter::HirEmitter(const TypedProgram &program, hir::Module &module, bool forDebugger)
    : context_(program, module) {
    context_.forDebugger = forDebugger;
}

void HirEmitter::emit() {
    callSites_.markSiteFunctions();
    functions_.declareFunctions();
    classes_.declareClasses();
    globals_.declareGlobals();
    foreign_.emitLoader();
    globals_
        .emitGlobalInitializers(); // before the queue is drained: lambdas in an initializer join it
    // Bodies found on the way (lambdas, generic copies) are appended and emitted in turn.
    for (size_t i = 0; i < functions_.pendingCount(); ++i)
        bodies_.emitFunction(functions_.pendingBody(i));
    context_.state.bindings.clear();
    foreign_.emitLoadResults();
    spawns_.emitSpawnThunks();
    callbacks_.emitCallbackLoops();
    // `check` compiles a file without `main` as well (DECISIONS.md K-182)
    if (context_.program.main != nullptr)
        bodies_.emitMainWrapper();
    nameTemporaries(context_.module);
}

} // namespace saqut::compiler
