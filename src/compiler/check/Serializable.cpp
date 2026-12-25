// See Serializable.h.
#include "compiler/check/Serializable.h"

#include "compiler/ProgramInfo.h"
#include "support/CompilerMutation.h"

#include <string_view>
#include <unordered_set>

namespace saqut::compiler {

namespace {

// The structs of std that stand for something of the operating system: a number that means
// nothing in another run (DECISIONS.md K-139).
bool isHandleStruct(const StructInfo &info) {
    static constexpr std::string_view kHandles[] = {"Connection",   "Listener", "Process",
                                                    "ProcessInput", "File",     "HttpServer",
                                                    "HttpExchange", "HttpBody", "HttpIncoming"};
    if (info.externHandle)
        return true;
    if (info.module == nullptr || !info.module->isStandard)
        return false;
    for (std::string_view name : kHandles)
        if (info.name == name)
            return true;
    return false;
}

class Search {
  public:
    // `path`: how the value is reached; empty for the value itself.
    std::string problem(Ty type, const std::string &path) {
        switch (type.kind()) {
        case TyKind::Array:
            return problem(type.element(), path.empty() ? "" : path + "[]");
        case TyKind::Optional:
            return problem(type.element(), path);
        case TyKind::Struct:
            return structProblem(type, path);
        case TyKind::Function:
            return at(path, type, "a function");
        case TyKind::Weak:
            return at(path, type, "a weak reference");
        case TyKind::Result:
            return at(path, type, "a Result");
        case TyKind::TypeParameter:
            if (type.typeParameter()->constraint == TypeParameterInfo::Constraint::Serializable)
                return "";
            return at(path, type, "a type parameter without the constraint `Serializable`");
        default:
            return "";
        }
    }

  private:
    static std::string at(const std::string &path, Ty type, const std::string &what) {
        std::string subject = tyName(type) + " is " + what;
        return path.empty() ? subject : path + " : " + subject;
    }
    std::string structProblem(Ty type, const std::string &path) {
        if (isChannelTy(type))
            return at(path, type, "a channel");
        if (isMutexTy(type))
            return at(path, type, "a mutex");
        if (isHandleTy(type))
            return at(path, type, "an atomic");
        StructInfo &info = *type.structInfo();
        if (info.classInfo != nullptr)
            return at(path, type, info.classInfo->isInterface ? "an interface" : "a class");
        if (isHandleStruct(info))
            return at(path, type, "a handle of the operating system");
        if (!seen_.insert(type.data()).second || ++depth_ > 200)
            return "";
        TypeBindings bindings = bindingsOf(type);
        for (const FieldInfo &field : info.fields) {
            std::string inner = problem(substitute(field.type, bindings).unshared(),
                                        (path.empty() ? tyName(type) : path) + "." + field.name);
            if (!inner.empty())
                return inner;
        }
        return "";
    }

    std::unordered_set<const void *> seen_;
    int depth_ = 0;
};

} // namespace

std::string serializeProblem(Ty type) { return Search().problem(type.unshared(), ""); }

} // namespace saqut::compiler
