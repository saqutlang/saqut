// The rule of Go and .NET (DECISIONS.md K-41): the type parameters are the nodes of a graph. A type
// argument that is exactly `T` is a flat edge from `T` to the parameter it is given to; `T` inside
// a larger argument (`T[]`, `opt<T>`, `N<T>`) is an expanding edge. An expanding edge on a cycle
// means every round asks for a bigger type, so the copies never end.
#include "compiler/InfiniteGenerics.h"

#include "compiler/CompilerMutation.h"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace saqut::compiler {

namespace {

using frontend::NodeKind;
using frontend::SyntaxNode;
using Parameter = const TypeParameterInfo *;

struct Edge {
    Parameter from, to;
    bool expands;
    const SyntaxNode *at; // the type argument, or the call that infers it
};

class Graph {
  public:
    explicit Graph(const TypedProgram &program) : program_(program) {}

    // `scope`: the type parameters of the declaration `node` is part of, which `owner` names.
    void declaration(const SyntaxNode &node, const ModuleScope &module,
                     const std::vector<TypeParameterInfo *> &scope, const std::string &owner) {
        module_ = &module;
        scope_ = &scope;
        for (Parameter parameter : scope)
            owners_[parameter] = owner;
        walk(node);
    }

    // The first expanding edge that lies on a cycle, null: none.
    const Edge *expandingCycle() const {
        std::unordered_map<Parameter, std::vector<Parameter>> next;
        for (const Edge &edge : edges_)
            next[edge.from].push_back(edge.to);
        for (const Edge &edge : edges_)
            if (edge.expands && reaches(next, edge.to, edge.from))
                return &edge;
        return nullptr;
    }

    std::string describe(Parameter parameter) const {
        return "`" + parameter->name + "` of `" + owners_.at(parameter) + "`";
    }

  private:
    static bool reaches(const std::unordered_map<Parameter, std::vector<Parameter>> &next,
                        Parameter start, Parameter goal) {
        std::vector<Parameter> pending{start};
        std::unordered_set<Parameter> seen;
        while (!pending.empty()) {
            Parameter current = pending.back();
            pending.pop_back();
            if (current == goal)
                return true;
            auto found = next.find(current);
            if (seen.insert(current).second && found != next.end())
                pending.insert(pending.end(), found->second.begin(), found->second.end());
        }
        return false;
    }

    void walk(const SyntaxNode &node) {
        if (node.kind == NodeKind::NamedType)
            typeUse(node);
        else if (node.kind == NodeKind::Call)
            call(node);
        for (const SyntaxNode *child : node.children)
            if (child != nullptr)
                walk(*child);
    }

    // The generic struct or class `Name<...>` names, null for the built in forms (as
    // TypeChecker::resolveType reads them).
    const StructInfo *genericNamed(const SyntaxNode &type) const {
        for (const char *builtIn :
             {"channel", "mutex", "atomic", "shared", "Result", "weak", "opt"})
            if (type.text == builtIn)
                return nullptr;
        auto found = module_->structs.find(std::string(type.text));
        return found == module_->structs.end() ? nullptr : found->second;
    }

    Parameter parameterNamed(const SyntaxNode &type) const {
        if (type.kind == NodeKind::NamedType && type.children.empty())
            for (Parameter parameter : *scope_)
                if (parameter->name == type.text)
                    return parameter;
        return nullptr;
    }

    void typeUse(const SyntaxNode &type) {
        const StructInfo *target = type.children.empty() ? nullptr : genericNamed(type);
        if (target == nullptr)
            return;
        for (size_t i = 0; i < type.children.size() && i < target->typeParameters.size(); ++i) {
            const SyntaxNode *argument = type.children[i];
            // `shared<T>` is the same type as `T` to the copies
            while (argument->kind == NodeKind::NamedType && argument->text == "shared" &&
                   argument->children.size() == 1)
                argument = argument->children[0];
            if (Parameter same = parameterNamed(*argument))
                edge(same, target->typeParameters[i], false, *type.children[i]);
            else
                inside(*argument, target->typeParameters[i], *type.children[i]);
        }
    }

    // Every parameter of the scope written somewhere inside `type` grows into `to`.
    void inside(const SyntaxNode &type, Parameter to, const SyntaxNode &at) {
        if (Parameter from = parameterNamed(type))
            edge(from, to, true, at);
        for (const SyntaxNode *child : type.children)
            if (child != nullptr)
                inside(*child, to, at);
    }

    // The inferred type arguments of a call of a generic function.
    void call(const SyntaxNode &node) {
        const FunctionInfo *target = nullptr;
        if (auto found = program_.spawns.find(&node); found != program_.spawns.end())
            target = found->second;
        else if (auto other = program_.callTargets.find(&node); other != program_.callTargets.end())
            target = other->second;
        auto written = program_.typeArguments.find(&node);
        // std generics never call back into user code: no cycle goes through them
        if (target == nullptr || written == program_.typeArguments.end() ||
            target->module->isStandard || compilerMutation() == 269) // mutation 269
            return;
        for (size_t i = 0; i < written->second.size() && i < target->typeParameters.size(); ++i) {
            Ty argument = written->second[i];
            for (Parameter from : *scope_) {
                if (argument.is(TyKind::TypeParameter) && argument.typeParameter() == from)
                    edge(from, target->typeParameters[i], false, node);
                else if (mentions(argument, from))
                    edge(from, target->typeParameters[i], true, node);
            }
        }
    }

    static bool mentions(Ty type, Parameter parameter) {
        if (type.is(TyKind::TypeParameter))
            return type.typeParameter() == parameter;
        if (type.data()->element != nullptr && mentions(type.element(), parameter))
            return true;
        for (Ty argument : type.parameters())
            if (mentions(argument, parameter))
                return true;
        return false;
    }

    void edge(Parameter from, Parameter to, bool expands, const SyntaxNode &at) {
        edges_.push_back({from, to, expands, &at});
    }

    const TypedProgram &program_;
    const ModuleScope *module_ = nullptr;
    const std::vector<TypeParameterInfo *> *scope_ = nullptr;
    std::unordered_map<Parameter, std::string> owners_;
    std::vector<Edge> edges_;
};

} // namespace

bool rejectInfiniteGenerics(const TypedProgram &program, frontend::DiagnosticSink &sink) {
    Graph graph(program);
    // only generic declarations have nodes: a program without them pays nothing
    for (const auto &info : program.structs)
        if (!info->typeParameters.empty() && !info->module->isStandard)
            graph.declaration(*info->node, *info->module, info->typeParameters, info->name);
    for (const auto &info : program.functions)
        if (!info->typeParameters.empty() && !info->module->isStandard)
            graph.declaration(*info->node, *info->module, info->typeParameters, info->name);
    const Edge *edge = graph.expandingCycle();
    if (edge == nullptr || compilerMutation() == 268) // mutation 268: infinite generics pass
        return false;
    sink.error(frontend::DiagnosticCode::InfiniteGeneric, edge->at->span,
               "infinite generic instantiation: " + graph.describe(edge->from) + " grows into " +
                   graph.describe(edge->to) +
                   " here, which leads back to it, so the copies would never end",
               "pass the type parameter on unwrapped");
    return true;
}

} // namespace saqut::compiler
