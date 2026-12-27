// See LoopSites.h.
#include "driver/LoopSites.h"

#include "compiler/ProgramInfo.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <filesystem>
#include <unordered_set>

namespace saqut::driver {

namespace {

using compiler::TypedProgram;
using frontend::NodeKind;
using frontend::SyntaxNode;

bool isLoop(NodeKind kind) {
    return kind == NodeKind::WhileStatement || kind == NodeKind::ForStatement ||
           kind == NodeKind::ForEachStatement || kind == NodeKind::WhileExpression ||
           kind == NodeKind::ForExpression || kind == NodeKind::ForEachExpression;
}

// The name an assignment changes: `a` of `a`, `a.x` and `a[i]`.
const SyntaxNode *baseOf(const SyntaxNode *target) {
    while ((target->kind == NodeKind::Member || target->kind == NodeKind::Index) &&
           !target->children.empty())
        target = target->children[0];
    return target;
}

// What one turn of a loop consists of. The initializer of a `for` and the sequence of a for-each
// run once, in front of the loop.
std::vector<const SyntaxNode *> turnOf(const SyntaxNode &loop) {
    std::vector<const SyntaxNode *> parts = loop.children;
    if (loop.kind == NodeKind::ForStatement || loop.kind == NodeKind::ForExpression)
        parts.erase(parts.begin());
    else if (loop.kind == NodeKind::ForEachStatement || loop.kind == NodeKind::ForEachExpression)
        parts = {loop.children[2]};
    std::vector<const SyntaxNode *> nodes;
    for (const SyntaxNode *part : parts)
        for (const SyntaxNode *node : frontend::collectNodes(*part))
            nodes.push_back(node);
    return nodes;
}

class SiteReader {
  public:
    SiteReader(const TypedProgram &program, const frontend::SourceFile &file)
        : program_(program), file_(file) {}

    void read(const SyntaxNode &loop, std::vector<LoopSite> &sites) {
        std::vector<const SyntaxNode *> nodes = turnOf(loop);
        bool calls = false;
        bool locks = false;
        std::unordered_set<std::string_view> rebound; // names that mean something else each turn
        for (const SyntaxNode *node : nodes) {
            calls = calls || node->kind == NodeKind::Call || node->kind == NodeKind::New ||
                    node->kind == NodeKind::SpawnStatement;
            locks = locks || node->kind == NodeKind::LockStatement;
            if (node->kind == NodeKind::Declarator || node->kind == NodeKind::ForEachStatement)
                rebound.insert(node->text);
            if (node->kind == NodeKind::Assignment && node->children[0]->kind == NodeKind::Name)
                rebound.insert(node->children[0]->text);
        }
        if (loop.kind == NodeKind::ForEachStatement || loop.kind == NodeKind::ForEachExpression)
            rebound.insert(loop.text);
        LoopSite site;
        site.begin = place(loop.span.begin);
        site.end = place(loop.span.end);
        // A value read under a lock taken on every turn must not be copied out of the loop.
        // mutation 1271: a call hides nothing; 1374: a lock hides nothing
        if ((!calls || compilerMutation() == 1271) && (!locks || compilerMutation() == 1374))
            noteReads(nodes, rebound, site);
        if (site.reads.empty())
            return;
        std::error_code failed;
        auto path =
            std::filesystem::weakly_canonical(std::filesystem::absolute(file_.name()), failed);
        site.file = failed ? file_.name() : path.string();
        sites.push_back(std::move(site));
    }

  private:
    SourcePlace place(size_t offset) const {
        frontend::LineColumn at = file_.lineColumn(offset);
        return {static_cast<unsigned>(at.line), static_cast<unsigned>(at.column)};
    }

    LoopSite::Value value(const SyntaxNode &node) const {
        std::string_view text = file_.text().substr(node.span.begin, node.span.length());
        return {place(node.span.begin), std::string(text)};
    }

    // A value that the user can copy into a local in front of the loop. `a.length` is not one: a
    // copy of it makes the loop slower (the check of the index no longer sees the array).
    bool isCopyable(const SyntaxNode &node) const {
        if (node.kind == NodeKind::Member)
            return program_.fieldIndices.count(&node) != 0 ||
                   compilerMutation() == 1273; // mutation 1273: `.length` is one as well
        if (node.kind != NodeKind::Name)
            return false;
        auto global = program_.valueReads.find(&node);
        return global != program_.valueReads.end() && !global->second->isConst;
    }

    // `a.b.c` and names only, starting from something that is the same on every turn: `a[i].b`
    // is another value each time and cannot be copied in front of the loop.
    bool staysTheSame(const SyntaxNode &node,
                      const std::unordered_set<std::string_view> &rebound) const {
        const SyntaxNode *part = &node;
        while (part->kind == NodeKind::Member)
            part = part->children[0];
        if (part->kind == NodeKind::This)
            return true;
        // mutation 1274: a value that changes with the turn is reported as well
        if (compilerMutation() == 1274)
            return true;
        if (part->kind != NodeKind::Name)
            return false;
        // a global that the loop assigns is still the same global
        return (part == &node && program_.valueReads.count(part) != 0) ||
               rebound.count(part->text) == 0;
    }

    void noteReads(const std::vector<const SyntaxNode *> &nodes,
                   const std::unordered_set<std::string_view> &rebound, LoopSite &site) const {
        for (const SyntaxNode *node : nodes)
            if (isCopyable(*node) && staysTheSame(*node, rebound))
                site.reads.push_back(value(*node));
    }

    const TypedProgram &program_;
    const frontend::SourceFile &file_;
};

} // namespace

std::vector<LoopSite> loopSites(const compiler::CheckedProgram &checked) {
    std::vector<LoopSite> sites;
    for (const compiler::SourceModule &module : checked.sources().modules) {
        // mutation 1276: the standard library's loops are the user's
        if (module.isStandard && compilerMutation() != 1276)
            continue;
        SiteReader reader(checked.program(), *module.file);
        for (const SyntaxNode *node : frontend::collectNodes(*module.unit))
            if (isLoop(node->kind))
                reader.read(*node, sites);
    }
    return sites;
}

} // namespace saqut::driver
