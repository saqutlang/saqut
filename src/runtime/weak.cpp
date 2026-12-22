// Weak references (docs/ADR.md ADR-5): one weak box per target, found through a table. The box is
// an ordinary counted runtime object whose target pointer is NOT counted; the target's RC_HAS_WEAK
// bit tells its death to clear the box. Each thread's memory has its own table: a value that
// crosses to another thread loses its boxes there (ADR-9/9).
#include "compiler/CompilerMutation.h"
#include "runtime/cycles.h"
#include "runtime/isolate.h"

extern "C" void *rt_new(const saqut::rt::TypeDesc *desc, int64_t size);

namespace saqut::rt {

namespace {

struct WeakBox {
    int64_t rc;
    const TypeDesc *desc;
    ObjHeader *target; // not counted; null once the target died
};
static_assert(sizeof(WeakBox) == 24);

// The box dies: the target (if it still lives) forgets the box.
void dropWeakBox(void *box) {
    ObjHeader *target = static_cast<WeakBox *>(box)->target;
    if (!target)
        return;
    currentMemory()->weakBoxes.erase(target);
    if (compiler::compilerMutation() != 158) // mutation 158: the target keeps a stale weak bit
        target->rc &= ~RC_HAS_WEAK;
}

} // namespace

extern "C" {

extern const TypeDesc rt_desc_weakbox;
const TypeDesc rt_desc_weakbox = {TYPEDESC_VERSION, KIND_OBJ, "weak",    (int64_t)sizeof(WeakBox),
                                  dropWeakBox,      nullptr,  CODE_VOID, 0,
                                  nullptr,          0,        0,         0,
                                  nullptr};

// weak_new: an owned (+1) box for `object` (the same box for the same target).
void *rt_weak_new(void *object) {
    auto *target = static_cast<ObjHeader *>(object);
    if (target->rc & RC_HAS_WEAK) {
        auto *box = static_cast<WeakBox *>(currentMemory()->weakBoxes.at(target));
        box->rc += 1;
        return box;
    }
    auto *box = static_cast<WeakBox *>(rt_new(&rt_desc_weakbox, (int64_t)sizeof(WeakBox)));
    box->target = target;
    currentMemory()->weakBoxes.emplace(target, box);
    target->rc |= RC_HAS_WEAK;
    return box;
}

// weak_get: the target retained (+1), or null when it died.
void *rt_weak_get(void *box) {
    ObjHeader *target = static_cast<WeakBox *>(box)->target;
    if (target)
        target->rc += 1;
    return target;
}

} // extern "C"

void weakTargetDied(void *object) {
    auto *target = static_cast<ObjHeader *>(object);
    auto &boxes = currentMemory()->weakBoxes;
    auto it = boxes.find(target);
    if (it == boxes.end())
        return;
    if (compiler::compilerMutation() !=
        157) // mutation 157: the box keeps pointing at the dead target
        static_cast<WeakBox *>(it->second)->target = nullptr;
    boxes.erase(it);
    target->rc &= ~RC_HAS_WEAK;
}

} // namespace saqut::rt
