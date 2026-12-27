// BodyEmitter: see BodyEmitter.h.
#include "compiler/emit/BodyEmitter.h"
#include "compiler/emit/CallSiteEmitter.h"
#include "compiler/emit/CallbackEmitter.h"
#include "compiler/emit/ConstructorEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/ForeignEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/GlobalEmitter.h"
#include "compiler/emit/OwnedParameterAnalysis.h"
#include "compiler/emit/ParameterEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/StatementEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "heavyir/RuntimeDeclarations.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

// A call that is no call: one load or one machine instruction emitted in place (std/ only).
static bool isInlineRead(const TypedProgram &program, const SyntaxNode &call) {
    auto target = program.callTargets.find(&call);
    if (target == program.callTargets.end() ||
        compilerMutation() == 244) // mutation 244: an inline read counts as a call
        return false;
    const FunctionInfo &callee = *target->second;
    // `__sqrt`: the square root instruction; with it `math.sqrt` is a leaf and needs no poll
    if (callee.primitive && callee.externName == hir::runtimeFunction(hir::RuntimeId::sqrt).name &&
        compilerMutation() != 727) // mutation 727: the square root counts as a call
        return true;
    Intrinsic kind = callee.intrinsic;
    return kind == Intrinsic::StringByte || kind == Intrinsic::StringLetters;
}

// A leaf body makes no call, creates nothing with `new`, and has no loop: it ends in bounded time
// by itself, so it needs no preemption poll at its entry (K-103 asks for the poll where a thread
// can run for long).
static bool isLeafBody(const TypedProgram &program, const SyntaxNode &node) {
    switch (node.kind) {
    case NodeKind::Call:
        if (!isInlineRead(program, node))
            return false;
        break;
    case NodeKind::New:
    case NodeKind::Catch:
    case NodeKind::WhileStatement:
    case NodeKind::ForStatement:
    case NodeKind::ForEachStatement:
    case NodeKind::WhileExpression:
    case NodeKind::ForExpression:
    case NodeKind::ForEachExpression:
        return false;
    default:
        break;
    }
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && !isLeafBody(program, *child))
            return false;
    return true;
}

void BodyEmitter::emitFunction(const PendingBody &body) {
    if (body.info == nullptr) {
        emitImplicitInit(body);
        return;
    }
    state_ = {};
    state_.bindings = body.bindings;
    FunctionInfo &info = *body.info;
    state_.info = &info;
    hir::Function *function = body.function;
    builder_.beginFunction(function);
    context_.locate(*info.node);
    builder_.setLocation(function, {fileId_, 0, 0});
    builder_.setFunctionDefinitionLine(
        function,
        static_cast<unsigned>(context_.fileOf(*info.node).lineColumn(info.node->span.begin).line));
    if (!isLeafBody(program_, *info.node))
        flow_.emitSafepoint(); // the poll at the start of the entry block (K-103); a leaf function
                               // needs none
    state_.constructorOwned = info.isConstructor
                                  ? ownedAnalysis_.ownedConstructorParameters(&info, body.classType)
                                  : std::vector<OwnedParameter>{};
    bindSignature(body, info);
    if (info.isConstructor)
        constructors_.beginConstructorBody(body.classType, constructors_.startsWithSuper(info));
    statements_.emitBlock(*info.node->children[2],
                          false); // the body's top level shares the parameters' scope
    if (info.isConstructor && !state_.terminated)
        constructors_.emitConstructorReturn();
    // Falling off the end releases the top-level locals and the parameter copies (scope 0). A void
    // function returns, a non-void one cannot reach here on a live path (the checker proved it).
    scopes_.popScope();
    if (info.isLambda && body.callbackBox != Ty::Error)
        scopes_.popScope(); // the body's references to the cells
    else if (info.isLambda)
        state_.scopes.pop_back(); // the captures own nothing
    if (!state_.terminated) {
        if (info.returnType == Ty::Void)
            builder_.retVoid();
        else
            builder_.unreachable();
    }
    state_.scopes.clear();
    roots_.instrument(body.function);
    builder_.endFunction();
}

// The hidden first parameter (`this`, the environment, the callback box), the declared ones and
// the call site.
void BodyEmitter::bindSignature(const PendingBody &body, FunctionInfo &info) {
    hir::Function *function = body.function;
    size_t first = 0; // a lambda's first HIR parameter is its environment, a method's `this`
    if (info.methodOf != nullptr && !info.isConstructor) {
        state_.self = function->params[0].get();
        first = 1;
    }
    if (info.isLambda && body.callbackBox != Ty::Error) {
        first = 1;
        scopes_.pushScope();
        callbacks_.bindCallbackCaptures(info, body.callbackBox, function->params[0].get());
    } else if (info.isLambda) {
        state_.shape = body.shape;
        state_.environment = function->params[0].get();
        first = 1;
        scopes_.pushScope(); // the captured names, outside the parameters' scope
        for (size_t i = 0; i < info.captures.size(); ++i)
            state_.scopes.back().names[info.captures[i].name] = {
                nullptr, context_.concrete(info.captures[i].type), static_cast<int>(i),
                state_.shape->cells[i]};
        if (state_.shape->self != Ty::Error)
            state_.selfCapture = static_cast<int>(info.captures.size());
    }
    scopes_.pushScope();
    for (size_t i = 0; i < info.parameters.size(); ++i)
        parameters_.bindParameter(info, i, function->params[i + first].get());
    if (callSites_.needsSite(info)) { // the three hidden parameters follow the declared ones
        size_t site = info.parameters.size() + first;
        state_.siteFile = function->params[site].get();
        state_.siteLine = function->params[site + 1].get();
        state_.siteColumn = function->params[site + 2].get();
    }
}

// A class without a constructor: its init function only runs the base's and the defaults.
void BodyEmitter::emitImplicitInit(const PendingBody &body) {
    const StructInfo &type = *body.classType.structInfo();
    FunctionState previous = std::move(state_);
    state_ = {};
    state_.bindings = body.bindings;
    if (compilerMutation() == 235) { // mutation 235: the call site of the previous body is kept
        state_.siteFile = previous.siteFile;
        state_.siteLine = previous.siteLine;
        state_.siteColumn = previous.siteColumn;
    }
    builder_.beginFunction(body.function);
    context_.locate(*type.node);
    builder_.setLocation(body.function, {fileId_, 0, 0});
    scopes_.pushScope();
    constructors_.beginConstructorBody(body.classType, false);
    constructors_.emitConstructorReturn();
    state_.scopes.clear();
    roots_.instrument(body.function);
    builder_.endFunction();
}

// The JIT calls `i64 @main()`. The user's `int main()` (32-bit) is wrapped so its result becomes
// the process exit code; a `void main()` exits with 0.
void BodyEmitter::emitMainWrapper() {
    hir::Type *i64 = builder_.intType(64, true);
    hir::Function *wrapper = builder_.declareFunction("main", i64, {});
    builder_.beginFunction(wrapper);
    builder_.clearCurrentLocation();
    hir::Function *user = functions_.functionOf(program_.main);
    if (foreign_.loader() != nullptr) // the libraries, before any global initializer (K-164)
        builder_.call(foreign_.loader(), {});
    if (globals_.initializer() != nullptr &&
        compilerMutation() != 111) // mutation 111: globals stay zero
        builder_.call(globals_.initializer(), {});
    hir::Instruction *result = builder_.call(user, {});
    if (!program_.spawns.empty() ||
        !program_.callbacks.empty()) // K-120/10: the program waits for its threads
        builder_.callRuntime(builder_.voidType(), "rt_wait_threads", {});
    globals_.releaseGlobals();
    if (program_.main->returnType == Ty::Int &&
        compilerMutation() != 27) // mutation 27: exit code lost
        builder_.ret(builder_.conv(types_.hirType(Ty::Int), result, i64));
    else
        builder_.ret(builder_.constSigned(i64, 0));
    builder_.endFunction();
}

} // namespace saqut::compiler::emit
