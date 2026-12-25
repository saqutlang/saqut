// An integer literal that `int` cannot hold, in a call of an overloaded name (DECISIONS.md L-2.4,
// L-4.5): the candidates that cannot hold it are dropped; `long` wins over `ulong`.
#include "compiler/check/BodyChecker.h"
#include "compiler/check/CallChecker.h"
#include "compiler/check/NumericRules.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

struct IntegerLiteral {
    const SyntaxNode *node = nullptr;
    bool negated = false;
};

// `5`, `-5`, `(-5)`; anything else gives no node.
IntegerLiteral integerLiteral(const SyntaxNode &argument) {
    if (argument.kind == NodeKind::Paren)
        return integerLiteral(*argument.children[0]);
    if (argument.kind == NodeKind::Integer)
        return {&argument, false};
    if (argument.kind == NodeKind::Unary && argument.text == "-") {
        IntegerLiteral inner = integerLiteral(*argument.children[0]);
        if (inner.node != nullptr && !inner.negated)
            return {inner.node, true};
    }
    return {};
}

bool holds(Ty type, const IntegerLiteral &literal) {
    return (isIntegerTy(type) || type == Ty::Decimal) &&
           literalFits(type, literal.node->integerValue, literal.negated);
}

} // namespace

bool CallChecker::isWideLiteral(const SyntaxNode &argument) {
    IntegerLiteral literal = integerLiteral(argument);
    return literal.node != nullptr && !literal.node->wide &&
           !literalFits(Ty::Int, literal.node->integerValue, literal.negated);
}

// Types the literals at `wide` (indices into `arguments`, which still holds `Error` for them and
// for the literals that wait for a type). False: more than one candidate is left, and reported.
bool CallChecker::checkWideLiterals(const SyntaxNode &node,
                                    const std::vector<FunctionInfo *> &overloads,
                                    std::vector<Ty> &arguments, const std::vector<size_t> &wide,
                                    size_t receivers) {
    auto argumentAt = [&](size_t i) -> const SyntaxNode & {
        return *node.children[i + 1 - receivers];
    };
    std::vector<const FunctionInfo *> left;
    for (const FunctionInfo *candidate : overloads) {
        size_t parameters = candidate->parameters.size();
        bool fits = candidate->variadic ? arguments.size() + 1 >= parameters
                                        : arguments.size() == parameters;
        for (size_t i = 0; fits && i < arguments.size(); ++i) {
            Ty parameter = parameterAt(*candidate, i);
            const SyntaxNode *composite = i < receivers ? nullptr : compositeLiteral(argumentAt(i));
            if (std::find(wide.begin(), wide.end(), i) != wide.end())
                fits = holds(parameter, integerLiteral(argumentAt(i)));
            else if (arguments[i] != Ty::Error)
                fits = arguments[i] == parameter;
            else if (composite != nullptr)
                fits = canBe(*composite, parameter);
        }
        if (fits)
            left.push_back(candidate);
    }
    // the one that has the same type as every other, or `long` against its `ulong`
    auto preferred = [&](const FunctionInfo *one) {
        return std::all_of(left.begin(), left.end(), [&](const FunctionInfo *other) {
            return other == one || std::all_of(wide.begin(), wide.end(), [&](size_t i) {
                       Ty mine = parameterAt(*one, i), theirs = parameterAt(*other, i);
                       // mutation 1002: `long` is not preferred over `ulong`
                       return mine == theirs || (mine == Ty::Long && theirs == Ty::Ulong &&
                                                 compilerMutation() != 1002);
                   });
        });
    };
    auto chosen = std::find_if(left.begin(), left.end(), preferred);
    bool several =
        left.size() > 1 &&
        (chosen == left.end() || std::find_if(chosen + 1, left.end(), preferred) != left.end());
    if (several) {
        std::string candidates;
        for (const FunctionInfo *candidate : left)
            candidates += (candidates.empty() ? "" : ", ") + signatureOf(*candidate, receivers);
        const SyntaxNode &first = argumentAt(wide.front());
        IntegerLiteral literal = integerLiteral(first);
        report(DiagnosticCode::NoMatchingOverload, node,
               "ambiguous call: the literal " + std::string(literal.negated ? "-" : "") +
                   std::string(literal.node->text) + " fits several candidates: " + candidates,
               "give the value a type first, for example `let value : long = ...;`");
        return false;
    }
    for (size_t i : wide) {
        // no candidate holds it: checked without a type, which reports it
        Ty expected = left.empty() ? Ty::Error : parameterAt(**chosen, i);
        arguments[i] = checkArgumentValue(argumentAt(i), expected);
    }
    return true;
}

} // namespace saqut::compiler
