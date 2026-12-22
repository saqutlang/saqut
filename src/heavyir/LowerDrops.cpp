#include "heavyir/LowerDrops.h"
#include "heavyir/LowerArrayAccess.h"
#include "heavyir/LowerCounters.h"

namespace saqut::hir::lowering {

L::Function *DropRegistry::drop(const Type *t) {
    auto it = drops_.find(t);
    if (it != drops_.end())
        return it->second;
    auto *f =
        out_.addFunction("drop." + mangle(t), lt_.voidTy(), {lt_.ptr()}, L::Linkage::Internal);
    f->args[0]->name = "p";
    f->attrs = L::FnAttr::NoInline | L::FnAttr::Cold;
    drops_[t] = f;
    dropQueue_.push_back(t);
    return f;
}

L::Value *DropRegistry::dropFnOrNull(const Type *t) {
    bool any = false;
    if (t->isObj())
        for (auto &f : t->def->fields)
            any |= f.type->hasRefs();
    if (t->isArray())
        any = t->elem->hasRefs();
    return any ? (L::Value *)out_.funcAddr(drop(t)) : b_.null();
}

const Type *DropRegistry::nextPending() {
    if (dropQueue_.empty())
        return nullptr;
    auto *t = dropQueue_.front();
    dropQueue_.pop_front();
    return t;
}

void DropEmitter::defineAll() {
    // drop functions are queued as they are needed (nested types may produce new ones)
    while (const Type *t = registry_.nextPending())
        defineDrop(t);
}

void DropEmitter::defineDrop(const Type *t) {
    auto *f = registry_.function(t);
    flow_.beginFunction(f);
    flow_.setLocation({});
    flow_.current().base = "entry";
    auto *entry = f->addBlock("entry");
    flow_.current().order.push_back(entry);
    flow_.enter(entry);
    L::Value *p = f->args[0].get();
    if (t->isObj())
        releaseFields(t, p);
    else if (t->isArray() &&
             t->elem->hasRefs()) // release every element (the runtime frees the data block)
        releaseElements(f, t, p);
    b_.ret();
    flow_.endFunction();
}

void DropEmitter::releaseFields(const Type *t, L::Value *p) {
    auto *lay = layout_.objLayout(t->def);
    for (size_t i = 0; i < t->def->fields.size(); ++i) {
        auto *ft = t->def->fields[i].type;
        if (!ft->hasRefs())
            continue;
        auto *fp = b_.gep(lay, p, {b_.intConst(lt_.i32(), 0), b_.intConst(lt_.i32(), (int)i + 2)});
        counters_.release(ft, b_.load(layout_.ty(ft), fp));
    }
}

void DropEmitter::releaseElements(L::Function *f, const Type *t, L::Value *p) {
    auto *data = flow_.carry(arrays_.arrayHeaderLoad(lt_.ptr(), p, ArrayAccess::ARR_DATA));
    auto *len = flow_.carry(arrays_.arrayHeaderLoad(lt_.i64(), p, ArrayAccess::ARR_LEN));
    auto *i = b_.var(lt_.i64(), "i", b_.i64(0));
    auto *head = f->addBlock("loop"), *body = f->addBlock("body"), *done = f->addBlock("done");
    flow_.current().order.insert(flow_.current().order.end(), {head, body, done});
    b_.br(head);
    flow_.enter(head);
    b_.condBr(b_.icmp(L::Pred::SLT, i, len), body, done);
    flow_.enter(body);
    flow_.current().base = "body";
    auto *e = b_.load(layout_.ty(t->elem), b_.gep(layout_.ty(t->elem), data, {i}));
    counters_.release(t->elem, e);
    b_.assign(i, b_.add(i, b_.i64(1)));
    b_.br(head);
    flow_.enter(done);
}

} // namespace saqut::hir::lowering
