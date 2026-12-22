// HIR generation (issue #312): turns a type-checked program into a HeavyIR module through the
// Builder (#310). RC follows docs/heavyir-ownership.md: reference values (string, array, struct)
// are counted; every owned (+1) value is either moved into a variable/container/return value or
// released.
//
// Value model: an expression yields a Val {value, ownership}. Plain = no RC (numbers, bool);
// Borrowed = a reference somebody else owns (literal, parameter, local variable); Owned = a +1
// temporary (concat result, call result) that the consumer must release or move. `fromContainer`:
// a borrowed value read out of an array element or a field; its owner can change it under us, so
// the rules 1 and 2 retain it around calls.
//
// Array/struct locals live in an `opt<T>` slot that starts as null (HIR demands an initial value
// and has no "empty array" constant; `uninit` cannot be declared in a branch or a loop, open
// question Q1). A declaration stores `opt_some` (the same pointer), a read is `opt_unwrap`.
#pragma once

#include "compiler/CastRules.h"
#include "compiler/PanicRoots.h"
#include "compiler/ProgramInfo.h"
#include "frontend/SourceFile.h"
#include "heavyir/Builder.h"
#include "heavyir/RuntimeDeclarations.h"

#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace saqut::compiler {

class HirEmitter {
  public:
    HirEmitter(const TypedProgram &program, hir::Module &module);
    // Emits every function and the `main` wrapper; the caller runs hir::verify afterwards.
    void emit();

  private:
    enum class Own { Plain, Borrowed, Owned };
    struct Val {
        hir::Value *value = nullptr;
        Own own = Own::Plain;
        Ty type = Ty::Error;
        bool fromContainer = false;
        bool fromField = false; // the container is a struct (separate mutation hooks)
        hir::Var *stamp =
            nullptr; // a temporary borrow: the epoch stamp its release compares (K-109)
    };
    struct Binding {
        hir::Value *value = nullptr; // a %parameter or a $variable
        Ty type = Ty::Error;
        int capture = -1;  // in a lambda body: the index of the captured outer name (value is null)
        bool cell = false; // `value` holds the heap cell of a variable a callback captures
    };
    struct Local {
        hir::Var *variable = nullptr;
        Ty slotType; // the variable's type: T, or opt<T> for a boxed array/struct local
    };
    struct Scope {
        std::unordered_map<std::string, Binding> names;
        std::vector<Local> references; // reference locals declared here, in declaration order
        struct Unlock {                // the scope of a `lock` block
            hir::Var *mutex = nullptr;
            Ty type = Ty::Error;
            std::string name;
            bool direct = false; // the lock variable's reference goes back to the mutex
            bool ownsMutex = false;
            std::string borrowedFrom; // the local whose reference of the mutex the block uses
        } unlock;
    };
    struct Loop {
        hir::Block *breakTarget = nullptr;
        hir::Block *continueTarget = nullptr;
        size_t scopeDepth = 0;           // scopes at or above this index die when the loop is left
        bool continueIsBackEdge = false; // `continue` jumps straight back to the condition (while)
    };
    struct LazyBlock { // a block that is only created when some branch really reaches it
        std::string name;
        hir::Block *block = nullptr;
    };
    struct YieldTarget { // the value form a `yield` gives its value to (HirEmitterValue.cpp)
        hir::Var *slot = nullptr;
        Ty type;             // the form's type (a loop: the array type)
        bool isLoop = false; // push into the array instead of leaving the branch
        LazyBlock *end = nullptr;
        size_t scopeDepth = 0; // scopes at or above this index die when the branch is left
    };

    // ---- HirEmitter.cpp: module level
    hir::Type *hirType(Ty type);
    hir::TypeDef *structDefinition(Ty type); // a struct or class type (with its type arguments)
    hir::Value *zeroValue(Ty type);
    void declareFunctions();
    void declareOne(FunctionInfo &info);
    hir::Function *standardFunction(const std::string &name);
    std::unordered_set<const void *> reachableFunctions() const;
    // A body to emit: a function, method, lambda or init function with its type bindings
    // (generics: one copy per set of type arguments, DECISIONS.md K-41).
    struct LambdaShape;
    struct PendingBody {
        FunctionInfo *info = nullptr; // null: the implicit init of `classType`
        hir::Function *function = nullptr;
        TypeBindings bindings;
        const LambdaShape *shape = nullptr;
        Ty classType;   // init functions
        Ty callbackBox; // a callback body: the obj with the channel and the captured cells
    };
    void emitFunction(const PendingBody &body);
    Ty concrete(Ty type) const { return substitute(type, bindings_).unshared(); }
    using InstanceKey = std::pair<const void *, std::vector<const void *>>;
    static InstanceKey instanceKey(const void *owner, const std::vector<Ty> &types);
    hir::Function *functionInstance(FunctionInfo &info, const std::vector<Ty> &arguments);
    hir::Function *methodFunction(FunctionInfo &method, Ty classType);
    void emitMainWrapper();
    // ---- HirEmitterGlobal.cpp: module-level variables (DECISIONS.md K-72)
    void declareGlobals();
    void emitGlobalInitializers();
    void releaseGlobals();
    Val readGlobal(const ModuleValueInfo &info);
    void storeIntoGlobal(const ModuleValueInfo &info, Val value, bool isInitialization);
    void emitGlobalAssignment(const frontend::SyntaxNode &node, const ModuleValueInfo &info);
    hir::Function *externFunction(const std::string &name, hir::Type *parameter);
    hir::Function *externFunction(const std::string &name, hir::Type *returnType,
                                  const std::vector<hir::Type *> &parameters);
    // The extern declaration of a runtime function, its signature from RuntimeFunctions.def.
    hir::Function *runtimeExtern(hir::RuntimeId id);
    hir::Type *runtimeType(hir::RuntimeType type);
    std::string uniqueName(const std::string &base);
    void locate(const frontend::SyntaxNode &node);

    // ---- HirEmitterRc.cpp: ownership helpers (the RC rules live here)
    void retainValue(const Val &value);
    // K-109 temporary borrow rule: a retain that a release of the same function undoes takes an
    // epoch stamp.
    void storeSlotBorrow(hir::Var *slot, const Val &value);
    hir::Var *newStamp();
    hir::Var *stampOf(hir::Var *local);
    void clearStamp(hir::Var *local);
    void releaseValue(const Val &value);
    void releaseIfOwned(const Val &value);
    void releaseScopes(size_t fromDepth); // release reference locals of scopes[fromDepth..]
    static bool isBoxed(Ty type);         // array/struct locals live in an opt<T> slot
    static Ty slotTypeOf(Ty type);
    hir::Var *declareLocal(Ty type, const std::string &name);
    Val readBinding(const Binding &binding);
    // The scope releases it at its end. `declared`: the type as written, with its `shared` marks.
    void keepReference(hir::Var *variable, Ty type, Ty declared = Ty::Error);
    Ty declaredType(const frontend::SyntaxNode &node) const;
    static bool outlivesSweep(Ty declared); // a panic cleanup cannot find it in the dead heap
    bool lockSetup_ = false;                // the values `lock` takes belong to its mutex block
    Val retainIfFromContainer(Val value, int elementMutation, int fieldMutation); // rules 1, 2
    Val spill(const Val &value);
    hir::Var *aliasOf(Ty type, hir::Value *value, const std::string &name);
    void storeIntoVariable(hir::Var *variable, Val value, bool isDeclaration);
    void bindParameter(const FunctionInfo &info, size_t index, hir::Value *parameter);

    // ---- HirEmitterExpr.cpp
    Val emitExpression(const frontend::SyntaxNode &node);
    Val emitExpressionKind(const frontend::SyntaxNode &node);
    Val emitBinary(const frontend::SyntaxNode &node);
    Val emitLogical(const frontend::SyntaxNode &node);
    Val emitUnary(const frontend::SyntaxNode &node);
    Val emitCall(const frontend::SyntaxNode &node);
    Val emitCallTo(const frontend::SyntaxNode &node, FunctionInfo &target,
                   const std::vector<const frontend::SyntaxNode *> &argumentNodes);
    // Handles (HirEmitterHandle.cpp)
    // Every obj and array type reachable from a `share`d value of `type` (ADR-9/5)
    void markShareable(hir::Type *type, int depth = 0);
    Val emitHandleCall(Intrinsic intrinsic, std::vector<Val> &arguments);
    Val emitNewHandle(Ty type, const std::vector<Val> &arguments);
    bool isReferenceSlot(Ty type);
    hir::Value *toSlot(Val value); // takes over one reference of `value`
    Val fromSlot(Ty type, hir::Value *bits);
    Val emitIntrinsic(const frontend::SyntaxNode &node, const FunctionInfo &target,
                      const std::vector<const frontend::SyntaxNode *> &argumentNodes);
    void packVariadic(const FunctionInfo &target,
                      const std::vector<const frontend::SyntaxNode *> &argumentNodes,
                      std::vector<Val> &arguments);
    Val applyBinary(const std::string &op, Ty operandType, const Val &left, const Val &right);
    std::vector<Val> emitOperands(const std::vector<const frontend::SyntaxNode *> &nodes);
    bool mayBranch(const frontend::SyntaxNode &node) const;
    Ty typeOf(const frontend::SyntaxNode &node) const;

    // ---- HirEmitterCast.cpp: `as` (the rules are in CastRules.cpp)
    Val emitCast(const frontend::SyntaxNode &node);
    hir::Value *wrapInteger(Ty from, Ty to, hir::Value *value);
    hir::Value *clampInteger(Ty from, Ty to, hir::Value *value);
    hir::Value *roundDouble(CastAction mode, Ty to, hir::Value *value);
    hir::Value *saturateToInteger(hir::Value *original, hir::Value *rounded, Ty to);

    // ---- HirEmitterArray.cpp: arrays and built-in members (#333)
    Val emitArrayLiteral(const frontend::SyntaxNode &node);
    Val arrayOf(const std::vector<Val> &values, Ty type);
    Val emitIndex(const frontend::SyntaxNode &node);
    Val emitMember(const frontend::SyntaxNode &node);
    Val emitMethodCall(const frontend::SyntaxNode &node);
    Val emitTypeCreate(const frontend::SyntaxNode &node);
    void emitIndexAssignment(const frontend::SyntaxNode &node);
    void emitForEach(const frontend::SyntaxNode &node);
    // ---- HirEmitterStringLoop.cpp: for-each over a string, UTF-8 decoding
    void emitStringForEach(const frontend::SyntaxNode &node);
    void emitUtf8Decode(hir::Value *text, hir::Var *index, hir::Var *width, hir::Var *current);
    // ---- HirEmitterStringCast.cpp: string conversions with `as` (DECISIONS.md L-3.10-3.13, K-73).
    // The bodies are saQut code in std/string.sqt (`stringToCodePoints`, `formatInteger`,
    // `parseInteger`); this layer only chooses the arguments and calls them (always inlined). The
    // byte copies are the memory instructions of HirEmitterIntrinsic.cpp; only the two double
    // conversions call the C++ runtime.
    Val emitStringConversion(const frontend::SyntaxNode &node, CastAction action, const Val &value,
                             Ty from, Ty to);
    Val emitFormatInteger(const Val &value, Ty from, std::string_view mode);
    Val emitElementText(const frontend::SyntaxNode &node, const Val &value);
    Val emitParseInteger(const frontend::SyntaxNode &node, const Val &value, Ty to,
                         std::string_view mode);
    hir::Value *emitStringToBytes(hir::Value *text);
    hir::Value *emitBytesToString(hir::Value *bytes);
    hir::Value *emitStringSlice(hir::Value *text, hir::Value *from, hir::Value *count);
    void emitPanic(const frontend::SyntaxNode &at, int code, bool atCaller = false);
    hir::Value *toIndex(hir::Value *intValue);
    hir::Value *toInt(hir::Value *longValue);

    // ---- HirEmitterOptional.cpp: the representation of a language opt<T>
    static bool isNativeOptional(Ty optionalType);
    hir::TypeDef *optionalStruct(Ty optionalType);
    hir::Value *optionalNone(Ty optionalType);
    hir::Value *optionalWrap(Ty optionalType, hir::Value *value);
    hir::Value *optionalHas(Ty optionalType, hir::Value *value);
    hir::Value *optionalGet(Ty optionalType, hir::Value *value);

    // ---- HirEmitterResult.cpp: Result<T>, Error, `?`, `catch`
    Ty errorTy() const;
    hir::TypeDef *resultStruct(Ty resultType);
    Val resultSuccess(Ty resultType, Val value);
    Val resultFailure(Ty resultType, Val error);
    hir::Value *resultFailed(Ty resultType, hir::Value *result);
    hir::Value *resultValue(Ty resultType, hir::Value *result);
    hir::Value *resultError(Ty resultType, hir::Value *result);
    Val emitErrorCall(const frontend::SyntaxNode &node);
    Val emitWeakCall(const frontend::SyntaxNode &node);
    Val emitWeakGet(const frontend::SyntaxNode &node);
    Val takeResultValue(const Val &left);
    Val emitPropagate(const frontend::SyntaxNode &node);
    Val emitResultChoice(const frontend::SyntaxNode &node, bool isCatch);

    // ---- HirEmitterValue.cpp: opt values and control flow as a value
    Val convertTo(Val value, Ty target);
    Val makeOwned(Val value);
    void storeRaw(hir::Var *slot, const Val &value);
    Val readSlot(hir::Var *slot, Ty type);
    void finishValueForm(LazyBlock &end);
    Val emitNull(const frontend::SyntaxNode &node);
    Val emitNullComparison(const frontend::SyntaxNode &node);
    Val emitOptionalChoice(const frontend::SyntaxNode &node, bool isElseBlock);
    Val emitIfExpression(const frontend::SyntaxNode &node);
    Val emitLoopExpression(const frontend::SyntaxNode &node);
    void emitYield(const frontend::SyntaxNode &node);

    // ---- HirEmitterStruct.cpp: structs (#315)
    Val emitStructLiteral(const frontend::SyntaxNode &node);
    Val emitFieldRead(const frontend::SyntaxNode &node);
    void emitFieldAssignment(const frontend::SyntaxNode &node);

    // ---- HirEmitterSwitch.cpp: enums and switch
    Val emitEnumValue(const frontend::SyntaxNode &node);
    Val emitEnumFrom(const frontend::SyntaxNode &node);
    hir::Value *caseMatches(const Val &subject, const frontend::SyntaxNode &value);
    void emitSwitchCases(const frontend::SyntaxNode &node, hir::Var *slot, Ty type, LazyBlock &end);
    void emitSwitchStatement(const frontend::SyntaxNode &node);
    Val emitSwitchExpression(const frontend::SyntaxNode &node);

    // ---- HirEmitterLambda.cpp: lambdas (DECISIONS.md L-5, heavyir-lowering "Stack references")
    struct LambdaShape {
        hir::TypeDef *environment = nullptr; // one field per capture
        hir::Function *function = nullptr;   // (stackref<environment>, parameters...)
        std::vector<bool> cells;             // capture i is the variable that holds a heap cell
    };
    LambdaShape &lambdaShape(FunctionInfo &info);
    Val emitLambda(const frontend::SyntaxNode &node);
    Val emitLocalCall(const frontend::SyntaxNode &node);
    hir::Value *captureField(int index);
    Val readCapture(const Binding &binding);
    void storeIntoCapture(const Binding &binding, Val value);

    // ---- HirEmitterThread.cpp: what crosses a thread boundary, `spawn`, for-each over a channel
    // (K-120, K-121)
    struct SpawnThunk {
        hir::Function *function = nullptr; // (i64 argument) -> void
        hir::TypeDef *arguments =
            nullptr; // obj with one field per parameter, null without parameters
        hir::Function *callee = nullptr;
    };
    Val emitCopy(const frontend::SyntaxNode &node);
    void emitTransferCheck(const frontend::SyntaxNode &argument, const Val &value);
    bool isShareTransfer(const frontend::SyntaxNode &argument) const;
    void emptyMovedLocal(const frontend::SyntaxNode &argument);
    void emitSpawn(const frontend::SyntaxNode &node);
    void emitSpawnThunks();
    // ---- HirEmitterSync.cpp
    void storeInNewMutex(const frontend::SyntaxNode &node, Val &mutex);
    void emitLock(const frontend::SyntaxNode &node);
    hir::Value *unlockValue(const Scope &scope); // null: no `lock` scope
    bool isDirectSlot(Ty type);
    bool canBorrowMutex(const frontend::SyntaxNode &node);
    // ---- HirEmitterLockGuard.cpp: what gets into and out of a protected value (ADR-9/7)
    void collectReadOnly(const frontend::SyntaxNode &node);
    Val leaveProtected(const frontend::SyntaxNode &node, Val value);
    hir::Value *ownSlot(Val value); // the slot of a value that crosses that edge
    Val enterProtected(const Val &container, Val value);
    int lockDepth_ = 0;                                         // inside the body of a `lock` block
    std::unordered_set<const frontend::SyntaxNode *> readOnly_; // reads that keep nothing
    void releaseDeadLocals(const frontend::SyntaxNode &call,
                           const std::vector<const frontend::SyntaxNode *> &arguments);
    Val emitChannelMember(BuiltinMember member, const Val &channel);
    Val emitSend(const frontend::SyntaxNode &argument, const Val &channel, const Val &moved,
                 Val value);
    void holdOperand(const frontend::SyntaxNode &argument, Val &value);
    Val checkedCapacity(const frontend::SyntaxNode &node, const Val &capacity);
    void emitChannelForEach(const frontend::SyntaxNode &node);
    // ---- HirEmitterCallback.cpp: `onMessage` and the heap cells of what it captures
    struct CallbackLoop {
        hir::Function *function = nullptr; // (i64 box) -> void
        hir::Function *body = nullptr;     // (box, value) -> void
        hir::Function *receive = nullptr;
        Ty box;
        Ty channel;
        TypeBindings bindings;
    };
    Ty syntheticStruct(const std::vector<std::pair<std::string, Ty>> &fields);
    Binding makeCell(Ty type, const Val &value, const std::string &name);
    Val readCell(const Binding &binding);
    hir::Value *cellObject(const Binding &binding);
    void emptyCell(const Binding &binding);
    void boxLoopVariable(const frontend::SyntaxNode &loop, Ty element);
    hir::Value *thisValue(Ty type);
    void storeIntoCell(const Binding &binding, Val value);
    void emitCallback(const frontend::SyntaxNode &node);
    void bindCallbackCaptures(const FunctionInfo &info, Ty box, hir::Value *environment);
    void emitCallbackLoops();
    std::vector<CallbackLoop> callbackLoops_;
    std::map<std::vector<const void *>, Ty> cellTypes_;
    std::vector<std::unique_ptr<StructInfo>> syntheticStructs_;
    std::vector<SpawnThunk> thunks_;
    const frontend::SyntaxNode *firstSpawn_ = nullptr; // of mutation 230

    // ---- HirEmitterClass.cpp / HirEmitterClassCall.cpp: classes (DECISIONS.md L-7.5-7.9)
    static bool isClass(Ty type);
    static bool isInterface(Ty type);
    hir::FnTable *methodTable(const StructInfo &owner); // null: the class adds no virtual slot
    hir::TypeDef *fieldsStruct(Ty classType);
    hir::Function *classInit(Ty classType);
    Ty fieldType(Ty owner, size_t index) const; // a field's type in a (generic) struct/class type
    void declareClassTables(const StructInfo &type);
    void declareClasses();
    bool isUnusedStandardClass(const StructInfo &type) const;
    void emitImplicitInit(const PendingBody &body);
    void beginConstructorBody(Ty classType, bool explicitSuper);
    void storeBaseFields(hir::Value *fields, const StructInfo &base);
    void emitFieldDefaults(const StructInfo &type);
    void emitConstructorReturn();
    // ---- HirEmitterOwned.cpp: owned constructor parameters (DECISIONS.md K-111)
    struct OwnedParameter {
        bool owned = false;  // the init function takes this parameter with a +1
        bool direct = false; // moved at its one top-level use; false: a local copy owns it
    };
    std::vector<OwnedParameter> ownedConstructorParameters(const FunctionInfo *constructor,
                                                           Ty classType);
    bool isOwnedSuperArgument(const frontend::SyntaxNode &statement, std::string_view name);
    void bindOwnedParameter(const FunctionInfo &info, size_t index, hir::Param *parameter);
    void releaseUnmovedParameters();
    void releaseArgumentsAfterInit(const hir::Function *init, const std::vector<Val> &arguments);
    static bool startsWithSuper(const FunctionInfo &constructor);
    Val emitSuperCall(const frontend::SyntaxNode &node);
    std::vector<Val> initArguments(const frontend::SyntaxNode &node, Ty classType);
    static std::vector<hir::Value *> valuesOf(const std::vector<Val> &values);
    Val emitNew(const frontend::SyntaxNode &node);
    Val emitThis(const frontend::SyntaxNode &node);
    Val upcast(Val value, Ty target);
    Val emitClassMethodCall(const frontend::SyntaxNode &node);
    Val readConstructorField(const frontend::SyntaxNode &node);
    void assignConstructorField(const frontend::SyntaxNode &node);

    // ---- HirEmitterStmt.cpp
    void emitStatement(const frontend::SyntaxNode &node);
    void emitBlock(const frontend::SyntaxNode &node, bool newScope);
    void emitDeclaration(const frontend::SyntaxNode &node);
    void emitAssignment(const frontend::SyntaxNode &node);
    void emitIf(const frontend::SyntaxNode &node);
    void emitWhile(const frontend::SyntaxNode &node);
    void emitFor(const frontend::SyntaxNode &node);
    Val widen(Val value);
    const frontend::SyntaxNode *countedBound(const frontend::SyntaxNode &node);
    void emitCountedFor(const frontend::SyntaxNode &node, const frontend::SyntaxNode &bound);
    const frontend::SyntaxNode *countedWhileBound(const frontend::SyntaxNode &node);
    void emitCountedLoop(const frontend::SyntaxNode *init, const frontend::SyntaxNode &condition,
                         const frontend::SyntaxNode &step, const frontend::SyntaxNode &body,
                         bool stepIsLast, const frontend::SyntaxNode &bound);
    void emitReturn(const frontend::SyntaxNode &node);
    void emitJump(bool isBreak);
    // K-115 loop splitting: `limit` is the end of the current chunk; `start` computes it, `done`
    // polls.
    struct Chunks {
        hir::Var *limit = nullptr;
        hir::Block *start = nullptr, *done = nullptr;
        bool active = false;
    };
    Chunks beginChunks(hir::Var *index, hir::Var *length, hir::Block *end);
    hir::Value *chunkBound(const Chunks &chunks,
                           hir::Var *length); // the value the inner condition compares with
    void finishChunks(const Chunks &chunks, hir::Var *index, hir::Var *length, hir::Block *end);
    void emitSafepoint();
    // K-115 addition: a loop in a std function whose body calls no user function value gets no loop
    // poll.
    bool callsFunctionValue(const frontend::SyntaxNode &node);
    struct PollScope {
        HirEmitter &emitter;
        bool saved;
        PollScope(HirEmitter &owner, const frontend::SyntaxNode &body);
        ~PollScope() { emitter.pollSuppressed_ = saved; }
    };
    bool pollSuppressed_ = false;
    std::vector<hir::Value *>
        eachIndices_; // the index variable of each array for-each being emitted // preemption poll
                      // (K-103); nothing under --preempt=off
    void pushScope() { scopes_.emplace_back(); }
    void popScope(); // releases the scope's string locals when control can still reach its end
    void startBlock(hir::Block *block);
    // Creates the block on first use (an unreferenced declared block would stay empty and fail
    // verification)
    hir::Block *useLazy(LazyBlock &lazy);
    const Binding *findBinding(const std::string &name) const;

    const TypedProgram &program_;
    hir::Module &module_;
    hir::Builder builder_;
    PanicRoots roots_{builder_};
    unsigned fileId_ = 0; // the HIR file of the last located node
    struct FileEntry {
        const frontend::SourceFile *file = nullptr;
        unsigned hirFile = 0;
    };
    // SourceFile id -> the file: a node is located in its own file (a const may be inlined into a
    // function of another file)
    std::unordered_map<uint32_t, FileEntry> files_;
    const frontend::SourceFile &fileOf(const frontend::SyntaxNode &node) const;
    FunctionInfo *info_ = nullptr;
    // The hidden call-site parameters of the std function being emitted (null elsewhere).
    hir::Value *siteFile_ = nullptr, *siteLine_ = nullptr, *siteColumn_ = nullptr;
    bool isFunction(const void *target) const;
    mutable std::unordered_set<const void *> functionSet_;
    // The std functions that take their call site (HirEmitterSite.cpp).
    std::unordered_set<const FunctionInfo *> siteFunctions_;
    bool needsSite(const FunctionInfo &info) const { return siteFunctions_.count(&info) != 0; }
    bool callsPanic(const FunctionInfo &info) const;
    void markSiteFunctions();
    void addSiteParameters(const FunctionInfo &info, std::vector<hir::Type *> &parameters,
                           std::vector<std::string> &names);
    std::vector<hir::Value *> siteArguments(const frontend::SyntaxNode &at);
    std::unordered_map<const FunctionInfo *, hir::Function *> hirFunctions_;
    std::unordered_map<const ModuleValueInfo *, hir::GlobalVariable *> globals_; // K-72
    hir::Function *initializer_ = nullptr; // sqt.init_globals; null when there is no global
    std::map<InstanceKey, LambdaShape> lambdaShapes_;  // per lambda and type bindings
    std::map<InstanceKey, hir::Function *> instances_; // generic functions and methods
    std::vector<PendingBody> pending_;                 // bodies still to emit, in order
    TypeBindings bindings_;                            // the body being emitted
    hir::Value *environment_ = nullptr;                // a lambda body: its stackref<environment>
    hir::Var *selfSlot_ = nullptr;                     // a callback body: `this`, from its box
    hir::Value *self_ = nullptr;                       // a method body: the receiver (`this`)
    const StructInfo *constructing_ = nullptr;         // an init function: its class
    Ty constructingType_;                              // ... with its type arguments
    std::vector<hir::Var *> fieldLocals_;              // an init function: one local per field
    std::vector<bool> fieldWritten_; // ... which of them already hold a stored value
    std::unordered_set<const frontend::SyntaxNode *>
        topLevelAssignments_;                      // ... assignments at the body's top level
    std::vector<OwnedParameter> constructorOwned_; // ... the verdict for its parameters
    struct MovableParameter {
        Ty type;
        bool moved = false;
    };
    std::unordered_map<hir::Value *, MovableParameter>
        movableParameters_; // owned %parameters of the init being emitted
    std::unordered_map<const StructInfo *, hir::FnTable *> tables_;
    std::unordered_map<const hir::FnTable *, const StructInfo *> tableOwners_;
    std::unordered_map<Ty, hir::TypeDef *> fieldStructs_;
    std::unordered_map<Ty, hir::Function *> classInits_;
    const LambdaShape *shape_ = nullptr; // a lambda body: its shape
    std::unordered_map<Ty, hir::TypeDef *> structDefinitions_;
    std::unordered_set<const hir::Var *> boxed_;             // $variables that are opt<T> slots
    std::unordered_map<Ty, hir::TypeDef *> optionalStructs_; // opt<T> of a non-reference T
    std::unordered_map<Ty, hir::TypeDef *> resultStructs_;   // Result<T>
    hir::Value *fileName_ = nullptr; // per function: the panic location's file
    std::vector<Scope> scopes_;
    std::vector<Loop> loops_;
    std::vector<YieldTarget> yieldTargets_;
    // owned copy of an assigned parameter -> its borrowed %parameter (only mutation 14 reads it)
    std::unordered_map<hir::Var *, hir::Value *> parameterCopies_;
    std::unordered_map<hir::Var *, hir::Var *>
        localStamps_;         // reference local -> its epoch stamp variable
    bool terminated_ = false; // the current block already has its terminator
    unsigned counter_ = 0;
};

} // namespace saqut::compiler
