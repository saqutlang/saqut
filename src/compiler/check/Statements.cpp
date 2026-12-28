// FlowChecker: statements. `checkStatement` returns true when control never falls through the
// statement; that drives the "missing return" analysis.
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

FlowChecker::FlowChecker(BodyChecker &check)
    : CheckerPart(check.context()), check_(check), types_(check.types), uses_(check.uses),
      standard_(check.standard) {}

bool FlowChecker::checkBlock(const SyntaxNode &node, bool newScope) {
    if (newScope)
        check_.scopes.pushScope();
    bool terminated = false;
    size_t outerDefers = body_.function.defers.size();
    for (const SyntaxNode *statement : node.children)
        terminated = checkStatement(*statement) || terminated;
    // DECISIONS.md K-194: the `defer`s of the block run here, so what they assign is not known after
    if (compilerMutation() != 1387) // mutation 1387: the facts survive the end of the block
        forgetDeferred(outerDefers);
    body_.function.defers.resize(outerDefers);
    if (newScope)
        check_.scopes.popScope();
    return terminated;
}

void FlowChecker::forgetDeferred(size_t from) {
    for (size_t i = from; i < body_.function.defers.size(); ++i)
        check_.scopes.forgetAssigned(*body_.function.defers[i]);
}

// let/const: every declarator needs a type and an initializer in this milestone.
void FlowChecker::checkDeclaration(const SyntaxNode &node) {
    bool isConst = node.kind == NodeKind::Const;
    for (const SyntaxNode *declarator : node.children) {
        if (declarator->children.empty())
            continue; // the parser reported the broken declarator
        InferredType inferred;
        if (isUntypedDeclarator(*declarator))
            inferred = check_.inferDeclaredType(*declarator, isConst);
        Ty declared = isUntypedDeclarator(*declarator)
                          ? inferred.type
                          : types_.resolveType(*declarator->children[0]);
        if (declared == Ty::Void) {
            report(DiagnosticCode::TypeMismatch, *declarator, "a variable cannot have type void");
            declared = Ty::Error;
        }
        bool late = declarator->children.size() < 2;
        if (late && isConst) {
            report(DiagnosticCode::UninitializedVariable, *declarator,
                   "`const " + std::string(declarator->text) + "` needs a value",
                   "a const is assigned once, where it is declared");
            late = false;
        } else if (late || inferred.checked) {
            // a late local is assigned later; an inferred `new` is checked above
        } else {
            const SyntaxNode &initializer = *declarator->children[1];
            if (declared == Ty::Error)
                context_.expectUnknown(initializer);
            Ty actual = initializer.kind == NodeKind::CopyArgument
                            ? check_.calls.checkArgumentValue(initializer, declared)
                            : check_.expressions.checkValue(initializer, declared);
            if (actual != Ty::Error && declared != Ty::Error && !types_.accepts(declared, actual))
                report(DiagnosticCode::TypeMismatch, *declarator->children[1],
                       "cannot initialize " + std::string(tyName(declared)) + " variable `" +
                           std::string(declarator->text) + "` with " + tyName(actual),
                       TypeResolver::conversionHint(declared, actual, check_.canPropagate()));
        }
        record(*declarator, declared); // the emitter converts the value to the declared type
        // The initializer is checked before the name enters scope: `let x : int = x;` is an error.
        Symbol symbol{declared, isConst, false};
        symbol.late = late;
        symbol.assigned = !late;
        std::string name(declarator->text);
        bool declaredNow = check_.scopes.declare(*declarator, name, symbol);
        if (declaredNow && late)
            body_.lateLocals.push_back(&body_.scopes.back()[name]);
        if (declaredNow && !late && !inferred.checked && declared.is(TyKind::Optional))
            narrowDeclared(*declarator, body_.scopes.back()[name]);
    }
}

// `let x : opt<T> = value` where the value cannot be null: x is known to hold one from here.
void FlowChecker::narrowDeclared(const SyntaxNode &declarator, Symbol &symbol) {
    const SyntaxNode &value = *declarator.children[1];
    if (!symbol.narrowable || !check_.expressions.cannotBeNull(value))
        return;
    symbol.narrowed = compilerMutation() != 1447; // mutation 1447: only a test narrows
    if (symbol.reassigned || check_.expressions.isNarrowedName(value))
        return;
    symbol.neverNull = true;
    check_.expressions.warnNullState(DiagnosticCode::NeverNullOptional, declarator,
                                     "`" + std::string(declarator.text) +
                                         "` can never be `null` here",
                                     "declare it as `" + tyName(symbol.type.element()) + "`");
}

// The type of an assignment target: a local, an array element (`a[i]`), and later a field. A
// built-in member (`a.length`) is read only. Ty::Error when it cannot be assigned (reported).
Ty FlowChecker::checkAssignmentTarget(const SyntaxNode &target) {
    if (target.kind == NodeKind::Index) {
        Ty element = check_.expressions.checkIndex(target);
        return check_.threads.rejectSharedWrite(target) ? Ty::Error : record(target, element);
    }
    if (target.kind == NodeKind::Member) {
        std::optional<MemberSignature> member = check_.members.resolveMember(target, false);
        if (!member)
            return Ty::Error;
        if (check_.threads.rejectSharedWrite(target))
            return Ty::Error;
        if (member->member == BuiltinMember::StructField) // `p.x = v` (also on a const p: 1.3)
            return record(target, member->result);
        report(DiagnosticCode::AssignToConst, target,
               "`" + std::string(target.text) + "` cannot be assigned",
               member->member == BuiltinMember::StaticValue ? "it is a `static const`" : "");
        return Ty::Error;
    }
    if (target.kind != NodeKind::Name) {
        report(DiagnosticCode::InvalidOperandType, target, "this expression cannot be assigned");
        return Ty::Error;
    }
    const Symbol *symbol = check_.scopes.resolveName(target, std::string(target.text), true);
    const ModuleValueInfo *global =
        symbol == nullptr ? check_.scopes.findModuleValue(std::string(target.text)) : nullptr;
    if (global != nullptr && global->isConst && compilerMutation() != 105) { // mutation 105
        bool imported = global->module != module_;
        report(DiagnosticCode::AssignToConst, target,
               "cannot assign to `" + std::string(target.text) + "`: it is a module-level const",
               imported ? "an imported const cannot be written; only an imported `let` can" : "");
        return Ty::Error;
    }
    if (global != nullptr) { // a global `let` (K-72): any file that can name it may write it
        program_.valueReads[&target] = global;
        uses_.noteRead(*global, target, true);
        return record(target, global->type);
    }
    if (symbol == nullptr) {
        report(DiagnosticCode::UndefinedName, target,
               "unknown name `" + std::string(target.text) + "`",
               check_.members.staticMemberHint(body_.currentClass, std::string(target.text)));
        return Ty::Error;
    }
    record(target, symbol->type);
    if (symbol->type.is(TyKind::Function)) { // DECISIONS.md L-5.4: a function is never kept
        report(DiagnosticCode::InvalidFunctionValue, target,
               "cannot assign to `" + std::string(target.text) + "`: it is a function");
        return Ty::Error;
    }
    if (symbol->isConst && compilerMutation() != 21)
        report(DiagnosticCode::AssignToConst, target,
               "cannot assign to `" + std::string(target.text) + "`: it is declared const",
               "declare it with `let` if it has to change");
    else if (symbol->isParameter) // #332: allowed; the emitter gives the parameter a local copy
        symbol->owner->assignedParameters[symbol->parameterIndex] = true;
    return symbol->type;
}

void FlowChecker::checkAssignment(const SyntaxNode &node) {
    const SyntaxNode &target = *node.children[0];
    body_.assigningField = node.text == "="; // `this.x += 1` in a constructor reads x first
    Ty targetType = checkAssignmentTarget(target);
    body_.assigningField = false;
    Symbol *late = nullptr;
    if (target.kind == NodeKind::Name) {
        const Symbol *symbol = check_.scopes.lookup(std::string(target.text));
        if (symbol != nullptr && symbol->late)
            late = const_cast<Symbol *>(symbol);
    }
    if (late != nullptr && !late->assigned && node.text != "=") // `x += 1` reads x first
        report(DiagnosticCode::UninitializedVariable, target,
               "`" + std::string(target.text) + "` is read before it is assigned on every path",
               "assign it with `=` first");
    Symbol *optional = target.kind == NodeKind::Name && targetType.is(TyKind::Optional)
                           ? check_.scopes.lookupLocal(std::string(target.text))
                           : nullptr;
    // `x += 1` on a narrowed opt computes with its value and leaves one there
    bool compound = optional != nullptr && node.text != "=" && optional->narrowed;
    if (compound) {
        targetType = targetType.element();
        program_.narrowedCompounds.insert(&node);
    }
    Ty value = check_.expressions.checkValue(*node.children[1], targetType);
    if (optional != nullptr)
        optional->narrowed =
            compound || (node.text == "=" && optional->narrowable &&
                         (check_.expressions.cannotBeNull(*node.children[1]) ||
                          compilerMutation() == 1441)); // mutation 1441: any value narrows
    if (late != nullptr) // assigning makes a late local readable (after its value is checked)
        late->assigned = true;
    if (target.kind == NodeKind::Member && target.children[0]->kind == NodeKind::This)
        if (Symbol *slot = check_.scopes.constructorSlot("this." + std::string(target.text)))
            slot->assigned = true; // a constructor assigned an own field
    if (value == Ty::Error || targetType == Ty::Error)
        return;
    if (node.text == "=") {
        std::string what = target.kind == NodeKind::Name
                               ? " variable `" + std::string(target.text) + "`"
                               : " element";
        if (!types_.accepts(targetType, value))
            report(DiagnosticCode::TypeMismatch, *node.children[1],
                   "cannot assign " + tyName(value) + " to " + tyName(targetType) + what,
                   TypeResolver::conversionHint(targetType, value, check_.canPropagate()));
        return;
    }
    std::string op(node.text.substr(0, node.text.size() - 1)); // `+=` -> `+`
    Ty result = check_.expressions.binaryResult(node, op, targetType, value);
    if (result != Ty::Error && result != targetType)
        report(DiagnosticCode::TypeMismatch, node, "invalid compound assignment");
}

// The state after an if: a late local is assigned (an opt is non-null) when every branch that
// reaches the end says so; a missing else is the path where the condition was false.
bool FlowChecker::checkIf(const SyntaxNode &node) {
    if (node.children[0]->kind == NodeKind::Let || node.children[0]->kind == NodeKind::Const) {
        report(DiagnosticCode::NotSupportedYet, *node.children[0], "there is no `if let`");
        return false;
    }
    check_.expressions.checkCondition(*node.children[0]);
    NullFacts facts = check_.scopes.factsOf(*node.children[0]);
    FlowState before = check_.scopes.assignmentState();
    check_.scopes.applyFacts(facts.whenTrue);
    bool thenTerminates = checkBlock(*node.children[1], true);
    FlowState afterThen = check_.scopes.assignmentState();
    check_.scopes.restoreAssignments(before);
    check_.scopes.applyFacts(facts.whenFalse);
    bool elseTerminates = false;
    if (node.children.size() >= 3) {
        const SyntaxNode &otherwise = *node.children[2];
        elseTerminates =
            otherwise.kind == NodeKind::Block ? checkBlock(otherwise, true) : checkIf(otherwise);
    }
    FlowState afterElse = check_.scopes.assignmentState();
    check_.scopes.mergeAssignments(afterThen, !thenTerminates, afterElse, !elseTerminates);
    return thenTerminates && elseTerminates;
}

// The body of a loop, with the states of the `break`s that leave it.
std::vector<FlowState> FlowChecker::checkLoopBody(const SyntaxNode &body) {
    ++body_.function.loopDepth;
    body_.function.breaks.emplace_back();
    body_.function.loopDefers.push_back(body_.function.defers.size());
    checkBlock(body, true);
    body_.function.loopDefers.pop_back();
    std::vector<FlowState> breaks = std::move(body_.function.breaks.back());
    body_.function.breaks.pop_back();
    --body_.function.loopDepth;
    return breaks;
}

// The `defer`s of the blocks a `break` leaves run on the way out.
void FlowChecker::recordBreak() {
    FlowState here = check_.scopes.assignmentState();
    if (compilerMutation() != 1388) // mutation 1388: a `break` runs no `defer`
        forgetDeferred(body_.function.loopDefers.back());
    body_.function.breaks.back().push_back(check_.scopes.assignmentState());
    check_.scopes.restoreFacts(here);
}

// A loop left by its condition knows the condition is false; one left by `break` knows what every
// `break` knew.
void FlowChecker::leaveLoop(const std::vector<Symbol *> &whenFalse,
                            const std::vector<FlowState> &breaks) {
    check_.scopes.applyFacts(whenFalse);
    if (compilerMutation() != 1444) // mutation 1444: a `break` is forgotten
        for (const FlowState &state : breaks)
            check_.scopes.meetFacts(state);
}

// A loop body may run zero times: what it assigns does not count after the loop. What it assigns
// is also unknown when it starts again.
void FlowChecker::checkWhile(const SyntaxNode &node) {
    check_.scopes.forgetAssigned(node);
    check_.expressions.checkCondition(*node.children[0]);
    NullFacts facts = check_.scopes.factsOf(*node.children[0]);
    FlowState before = check_.scopes.assignmentState();
    check_.scopes.applyFacts(facts.whenTrue);
    std::vector<FlowState> breaks = checkLoopBody(*node.children[1]);
    check_.scopes.restoreAssignments(before);
    leaveLoop(facts.whenFalse, breaks);
}

// for (init; condition; step) { body }: the initializer's variable lives in a scope of its own.
void FlowChecker::checkFor(const SyntaxNode &node) {
    check_.scopes.pushScope();
    const SyntaxNode &init = *node.children[0];
    if (init.kind != NodeKind::Missing)
        checkStatement(init);
    const SyntaxNode &condition = *node.children[1];
    const SyntaxNode &step = *node.children[2];
    const SyntaxNode &body = *node.children[3];
    check_.scopes.forgetAssigned(condition);
    check_.scopes.forgetAssigned(step);
    check_.scopes.forgetAssigned(body);
    NullFacts facts;
    if (condition.kind != NodeKind::Missing) {
        check_.expressions.checkCondition(condition);
        facts = check_.scopes.factsOf(condition);
    }
    FlowState before = check_.scopes.assignmentState();
    if (step.kind != NodeKind::Missing) {
        check_.scopes.applyFacts(facts.whenTrue);
        check_.scopes.forgetAssigned(body);
        checkStatement(step);
    }
    check_.scopes.restoreFacts(before);
    check_.scopes.applyFacts(facts.whenTrue);
    std::vector<FlowState> breaks = checkLoopBody(body);
    check_.scopes.restoreAssignments(before);
    leaveLoop(facts.whenFalse, breaks);
    check_.scopes.popScope();
}

void FlowChecker::checkReturn(const SyntaxNode &node) {
    if (check_.scopes.inConstructor())
        check_.scopes.checkConstructorComplete(node);
    if (body_.function.current->isDefer && compilerMutation() != 1331) { // mutation 1331
        report(DiagnosticCode::JumpOutsideLoop, node, "`return` cannot leave a `defer` block",
               "a `defer` block runs to its end; write an `if` around the rest");
        for (const SyntaxNode *child : node.children)
            check_.expressions.checkValue(*child, Ty::Error);
        return;
    }
    Ty expected = body_.function.current->returnType;
    std::string owner = body_.function.current->isLambda
                            ? "the lambda"
                            : "function `" + body_.function.current->name + "`";
    if (node.children.empty()) {
        bool voidResult = expected.is(TyKind::Result) && expected.element() == Ty::Void;
        if (expected != Ty::Void && expected != Ty::Error && !voidResult)
            report(DiagnosticCode::ReturnTypeMismatch, node,
                   owner + " must return " + tyName(expected));
        return;
    }
    if (expected == Ty::Error)
        context_.expectUnknown(*node.children[0]);
    Ty actual = check_.expressions.checkValue(*node.children[0], expected);
    if (expected == Ty::Void) {
        report(DiagnosticCode::ReturnTypeMismatch, node,
               owner + " returns void and cannot return a value");
    } else if (actual != Ty::Error && expected != Ty::Error && !types_.accepts(expected, actual)) {
        report(DiagnosticCode::ReturnTypeMismatch, node,
               owner + " returns " + tyName(expected) + ", found " + tyName(actual),
               TypeResolver::conversionHint(expected, actual, check_.canPropagate()));
    }
}

// for-each (#309 round 5): the loop variable's type is written and must equal the element type;
// `const e` cannot be assigned, `let e` is a local copy. The emitter lowers it to an index loop.
void FlowChecker::checkForEach(const SyntaxNode &node) {
    check_.scopes.pushScope();
    Ty declared = types_.resolveType(*node.children[0]);
    bool twoNames = node.children.size() > 3;
    if (const SyntaxNode *subject = bytesSubject(*node.children[1])) {
        // `s.bytes()` (DECISIONS.md K-76): the bytes of a string, the loop variable is a `byte`
        Ty text =
            check_.expressions.demand(*subject, check_.expressions.checkValue(*subject, Ty::Error));
        if (twoNames)
            reportSecondName(node);
        if (text != Ty::Error && text != Ty::String)
            report(DiagnosticCode::TypeMismatch, *subject,
                   "`bytes()` needs a string, found " + tyName(text));
        else if (declared != Ty::Error && declared != Ty::Byte)
            report(DiagnosticCode::TypeMismatch, node,
                   "the loop variable has type " + tyName(declared) + " but `bytes()` gives byte",
                   "write `" + std::string(node.isConst ? "const " : "let ") +
                       std::string(node.text) + " : byte`");
        return checkForEachBody(node, declared, false);
    }
    // an array literal takes its element type from the loop variable
    Ty sequenceHint = declared == Ty::Error ? Ty::Error : Ty::arrayOf(declared);
    Ty sequence = check_.expressions.demand(
        *node.children[1], check_.expressions.checkValue(*node.children[1], sequenceHint));
    bool walkedClass = sequence != Ty::Error && !isChannelTy(sequence) &&
                       sequence.structInfo() != nullptr &&
                       sequence.structInfo()->classInfo != nullptr;
    if (walkedClass)
        return checkClassForEach(node, declared, sequence);
    if (twoNames && sequence != Ty::Error)
        reportSecondName(node);
    if (sequence == Ty::String) {
        // a string gives its letters as `uint` code points or one-letter `string`s (DECISIONS.md
        // K-76)
        if (declared != Ty::Error && declared != Ty::Uint && declared != Ty::String)
            report(DiagnosticCode::TypeMismatch, node,
                   "the loop variable has type " + tyName(declared) +
                       " but the characters of a string are `uint` code points or `string` letters",
                   "write `" + std::string(node.isConst ? "const " : "let ") +
                       std::string(node.text) + " : uint`");
        program_.stringLoopElements[&node] = declared; // the emitter reads the element kind
        return checkForEachBody(node, declared, false);
    }
    if (isChannelTy(sequence)) { // K-121/8: receives until the channel is closed and drained
        Ty element = sequence.parameters()[0];
        if (declared != Ty::Error && declared != element)
            report(DiagnosticCode::TypeMismatch, node,
                   "the loop variable has type " + tyName(declared) + " but the channel carries " +
                       tyName(element));
        MethodInfo *receive = TypeResolver::findMethod(sequence.structInfo(), "receive");
        program_.channelLoops[&node] = receive->function;
        uses_.noteMethodCall(*receive);
        return checkForEachBody(node, declared, false);
    }
    if (sequence != Ty::Error && !sequence.is(TyKind::Array)) {
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "for-each needs an array, found " + tyName(sequence));
    } else if (sequence != Ty::Error && declared != Ty::Error &&
               declared !=
                   (sequence.isShared() ? Ty::sharedOf(sequence.element()) : sequence.element()) &&
               compilerMutation() != 38) { // mutation 38
        report(DiagnosticCode::TypeMismatch, node,
               "the loop variable has type " + tyName(declared) + " but the elements are " +
                   tyName(sequence.element()),
               "write `" + std::string(node.isConst ? "const " : "let ") + std::string(node.text) +
                   " : " + tyName(sequence.element()) + "`");
    }
    checkForEachBody(node, declared, sequence.is(TyKind::Array));
}

// Only a walk over a class gives two names; an array's index has no for-each form.
void FlowChecker::reportSecondName(const SyntaxNode &node) {
    report(DiagnosticCode::ForEachIndexNotSupported, *node.children[3],
           "two loop variables are only for a class with `key()` and `value()`",
           "use a classic `for (let i : int = 0; i < n; i += 1)` loop when you need the index");
}

// The part every for-each source shares: declare the loop variable and check the body.
void FlowChecker::checkForEachBody(const SyntaxNode &node, Ty declared, bool overArray) {
    check_.scopes.declare(node, std::string(node.text), {declared, node.isConst, false});
    if (node.children.size() > 3) {
        const SyntaxNode &second = *node.children[3];
        check_.scopes.declare(second, std::string(second.text),
                              {types_.resolveType(*second.children[0]), second.isConst, false});
    }
    check_.scopes.forgetAssigned(*node.children[2]);
    FlowState before = check_.scopes.assignmentState();
    body_.function.eachLoops.push_back(overArray);
    std::vector<FlowState> breaks = checkLoopBody(*node.children[2]);
    body_.function.eachLoops.pop_back();
    check_.scopes.restoreAssignments(before);
    leaveLoop({}, breaks);
    check_.scopes.popScope();
}

bool FlowChecker::checkStatement(const SyntaxNode &node) {
    switch (node.kind) {
    case NodeKind::Let:
    case NodeKind::Const:
        checkDeclaration(node);
        return false;
    case NodeKind::Assignment:
        checkAssignment(node);
        return false;
    case NodeKind::ExpressionStatement: {
        const SyntaxNode *value = node.children[0];
        while (value->kind == NodeKind::Paren)
            value = value->children[0];
        if (value->kind == NodeKind::Catch || value->kind == NodeKind::Else)
            body_.discarded = value;
        warnIgnoredResult(*node.children[0],
                          check_.expressions.checkExpression(*node.children[0], Ty::Error));
        return false;
    }
    case NodeKind::Block:
        return checkBlock(node, true);
    case NodeKind::IfStatement:
        return checkIf(node);
    case NodeKind::WhileStatement:
        checkWhile(node);
        return false;
    case NodeKind::ForStatement:
        checkFor(node);
        return false;
    case NodeKind::SpawnStatement:
        check_.threads.checkSpawn(node);
        return false;
    case NodeKind::LockStatement:
        return check_.threads.checkLock(node);
    case NodeKind::Defer:
        check_.calls.checkDefer(node);
        body_.function.defers.push_back(&node);
        return false;
    case NodeKind::Return:
        checkReturn(node);
        return true;
    case NodeKind::Yield:
        return checkYield(node);
    case NodeKind::SwitchStatement:
        return checkSwitchStatement(node);
    case NodeKind::Break:
    case NodeKind::Continue:
        if (body_.function.loopDepth == 0)
            report(DiagnosticCode::JumpOutsideLoop, node,
                   std::string("`") + (node.kind == NodeKind::Break ? "break" : "continue") +
                       (body_.function.current != nullptr && body_.function.current->isDefer
                            ? "` cannot leave a `defer` block"
                            : "` is only allowed inside a loop"));
        else if (node.kind == NodeKind::Break && !body_.function.breaks.empty())
            recordBreak();
        return true;
    case NodeKind::EmptyStatement:
    case NodeKind::ErrorStatement:
        return false;
    case NodeKind::ForEachStatement:
        checkForEach(node);
        return false;
    case NodeKind::Function:
        report(DiagnosticCode::NotSupportedYet, node, "nested functions are not supported");
        return false;
    default:
        report(DiagnosticCode::NotSupportedYet, node, "this statement is not supported yet");
        return false;
    }
}

} // namespace saqut::compiler
