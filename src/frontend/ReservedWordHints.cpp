// The hints of the reserved words (ReservedWordHints.h). Every spelling shown here compiles.
#include "frontend/ReservedWordHints.h"
#include "support/CompilerMutation.h"

namespace saqut::frontend {

std::string_view reservedWordHint(TokenKind kind) {
    if (compilerMutation() == 570) // mutation 570: a reserved word gets no hint
        return {};
    switch (kind) {
    case TokenKind::Static:
        return "`static` marks a member of a class, a method or a `const`: "
               "`class Limits { public static const max : int = 10; }`; at file level write a "
               "function or a `const` without it";
    case TokenKind::Virtual:
    case TokenKind::Override:
        return "`virtual` and `override` mark a class method, one of them per method: "
               "`public virtual int area() { ... }`";
    case TokenKind::Protected:
        return "`protected` is an access modifier of a class member: `protected total : int;`";
    case TokenKind::Extends:
        return "`extends` is written after the class name: `class Circle extends Shape { ... }`";
    case TokenKind::Implements:
        return "`implements` is written after the class name: "
               "`class Circle implements Shape { ... }`";
    case TokenKind::Interface:
        return "an interface is declared at file level: `interface Shape { int area(); }`";
    case TokenKind::Super:
        return "`super(...);` is written in a constructor, to call the constructor of the base "
               "class";
    case TokenKind::Weak:
        return "a weak reference has the type `weak<Node>` and is made with `weak(node)`";
    case TokenKind::In:
        return "`in` belongs to a for-each: `for (const item : int in items) { ... }`";
    case TokenKind::Try:
    case TokenKind::Throw:
    case TokenKind::Finally:
        return "there are no exceptions: a function that can fail returns a `Result<T>` and says "
               "`return Error(\"...\");`; its caller passes the failure on with `?` or handles it "
               "with `catch e { ... }`";
    case TokenKind::Match:
        return "`switch` chooses by a value: "
               "`switch (n) { case 1: print(\"one\"); default: print(\"other\"); }`";
    case TokenKind::Constructor:
        return "a constructor has the name of its class: `class Point { public Point() { } }`";
    case TokenKind::Async:
    case TokenKind::Await:
        return "there is no `async`/`await`: `spawn work(results);` starts a function beside this "
               "one, and its result comes back over a `channel<int>`";
    case TokenKind::Union:
        return "there are no union types: give the shapes one `interface` and write a class for "
               "each; an `enum` holds names only, no data";
    case TokenKind::Abstract:
        return "there are no abstract classes: declare the methods in an `interface`, or give the "
               "base class a `virtual` method";
    case TokenKind::Is:
    case TokenKind::Instanceof:
    case TokenKind::Typeof:
        return "there is no type test: a value has the type written in its declaration; to act "
               "differently per class, call an `interface` or `virtual` method";
    case TokenKind::Operator:
        return "operators cannot be overloaded: write a method with a name, "
               "`public int plus(other : int) { ... }`";
    case TokenKind::Defer:
        return "there is no `defer`: write the cleanup call before every `return` (a `?` returns "
               "too)";
    case TokenKind::Macro:
        return "there are no macros: write a function";
    default:
        return {};
    }
}

std::string skippedMessage(std::string_view what, const Token &token) {
    bool supported = false;
    switch (token.kind) {
    case TokenKind::Static:
    case TokenKind::Virtual:
    case TokenKind::Override:
    case TokenKind::Protected:
    case TokenKind::Extends:
    case TokenKind::Implements:
    case TokenKind::Interface:
    case TokenKind::Super:
    case TokenKind::Weak:
    case TokenKind::In:
        supported = true;
        break;
    default:
        break;
    }
    if (supported && compilerMutation() != 624) // mutation 624: "not supported yet" for all
        return "`" + std::string(token.text) + "` cannot be written here; the construct is skipped";
    return std::string(what) + " not supported yet; the construct is skipped";
}

} // namespace saqut::frontend
