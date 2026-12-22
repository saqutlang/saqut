// Walks the references an object holds, over its TypeDesc field tables (transfer.cpp, handle.cpp,
// lock_guard.cpp). The cycle collector has its own read-only walk (cycles.cpp).
#pragma once

#include "runtime/rt.h"

namespace saqut::rt {

inline bool isString(const ObjHeader *o) { return o->desc->kind == KIND_STRING; }
// A channel, mutex or atomic (runtime/handle.h).
inline bool isHandle(const ObjHeader *o) { return (o->desc->flags & TYPEDESC_HANDLE) != 0; }

template <typename Visit>
void walkFieldSlots(const FieldDesc *fields, uint32_t count, char *base, Visit &visit) {
    for (uint32_t i = 0; i < count; ++i) {
        const FieldDesc &field = fields[i];
        if (field.code == CODE_REF || field.code == CODE_OPT) {
            auto **slot = reinterpret_cast<ObjHeader **>(base + field.offset);
            if (*slot)
                visit(slot);
        } else if (field.code == CODE_STRUCT && (field.flags & FIELD_HAS_REFS)) {
            walkFieldSlots(field.type->fields, field.type->fieldCount, base + field.offset, visit);
        }
    }
}

// visit(ObjHeader **slot) for every non-null reference `o` holds.
template <typename Visit> void forEachSlot(ObjHeader *o, Visit visit) {
    const TypeDesc *desc = o->desc;
    if (desc->kind == KIND_OBJ) {
        walkFieldSlots(desc->fields, desc->fieldCount, reinterpret_cast<char *>(o), visit);
    } else if (desc->kind == KIND_ARRAY) {
        auto *array = reinterpret_cast<ArrayHeader *>(o);
        char *data = static_cast<char *>(array->data);
        if (desc->elemCode == CODE_REF || desc->elemCode == CODE_OPT) {
            for (int64_t i = 0; i < array->len; ++i) {
                auto **slot = reinterpret_cast<ObjHeader **>(data + i * desc->elemSize);
                if (*slot)
                    visit(slot);
            }
        } else if (desc->elemCode == CODE_STRUCT && desc->elem && desc->elem->fieldCount) {
            for (int64_t i = 0; i < array->len; ++i)
                walkFieldSlots(desc->elem->fields, desc->elem->fieldCount,
                               data + i * desc->elemSize, visit);
        }
    }
}

} // namespace saqut::rt
