// The hints of the reserved words (ReservedWordHints.h). Every spelling shown here compiles.
#include "frontend/ReservedWordHints.h"
#include "support/CompilerMutation.h"

namespace saqut::frontend {

std::string_view reservedWordHint(TokenKind kind) {
    if (compilerMutation() == 570) // mutation 570: a reserved word gets no hint
        return {};
    switch (kind) {
    case TokenKind::Static:
        return "there are no static members: instead of a static method write a function at file "
               "level (outside the class), instead of a static field a file-level `let` or `const`";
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
    default:
        return {};
    }
}

} // namespace saqut::frontend
