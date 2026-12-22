// The type descriptors (rt.h)
// rt.typedesc = { i32 version, i32 kind, ptr name, i64 size, ptr drop, ptr elem,
//                 i32 elemCode, i32 fieldCount, ptr fields, i64 elemSize }
#pragma once

#include "heavyir/CycleAnalysis.h"
#include "heavyir/LowerDrops.h"
#include "heavyir/LowerLiterals.h"

namespace saqut::hir::lowering {

class DescriptorEmitter {
  public:
    DescriptorEmitter(const LowerContext &context, TypeLayout &layout, LiteralPool &literals,
                      const RuntimeDeclarations &runtime, const CycleAnalysis &cycles,
                      const FunctionMap &functions, DropRegistry &drops)
        : out_(context.out), lt_(context.types), layout_(layout), literals_(literals),
          runtime_(runtime), cycles_(cycles), funcs_(functions), drops_(drops) {}

    // The single descriptor of a type (a heap type or a struct). The global is created first, then
    // filled: this is how self-referencing types (obj Node { next: opt<Node> }) are resolved.
    L::Global *desc(const Type *t);
    // The identity of a table shape: a read-only global holding its name; only its address matters
    L::Global *tableShape(const FnTable *t);

  private:
    // the descriptor members that describe what the value holds
    struct Contents {
        L::Value *size = nullptr, *elem = nullptr, *fields = nullptr, *elemSize = nullptr;
        uint32_t elemCode = 0 /* rt::CODE_VOID */, fieldCount = 0;
    };
    Contents arrayContents(const Type *t);
    Contents fieldContents(const Type *t, const std::string &m);
    L::Global *fieldTable(const TypeDef &d, L::Type *lay, unsigned base, const std::string &m);
    // target descriptor of REF/OPT/STRUCT fields; null for the others
    L::Value *targetDesc(const Type *t);
    // TableDesc[N] = { ptr shape, ptr functions } x N; functions = ptr[slots] (rt.h)
    L::Global *functionTables(const TypeDef &d, const std::string &m);

    L::Module &out_;
    L::TypeContext &lt_;
    TypeLayout &layout_;
    LiteralPool &literals_;
    const RuntimeDeclarations &runtime_;
    const CycleAnalysis &cycles_;
    const FunctionMap &funcs_;
    DropRegistry &drops_;
    std::unordered_map<const Type *, L::Global *> descs_;
    std::unordered_map<const FnTable *, L::Global *> shapes_;
};

} // namespace saqut::hir::lowering
