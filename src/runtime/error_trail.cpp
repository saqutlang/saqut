// The runtime side of error_trail.h.
#include "runtime/error_trail.h"

#include "runtime/RuntimeFunctions.h"
#include "runtime/heap.h"
#include "support/CompilerMutation.h"

#include <string>

namespace saqut::rt {

namespace {

// One more reference to `object` (null: nothing), whatever kind of count it has.
void keep(void *object) {
    if (object == nullptr)
        return;
    auto *header = static_cast<ObjHeader *>(object);
    if (header->rc >= 0)
        ++header->rc;
    else if (header->rc != RT_IMMORTAL)
        rt_frozen_retain(object);
}

// `before` with `site` added (+1).
ErrorTrail *extended(const ErrorTrail *before, void *site) {
    // mutation 1041: a path grows without a limit
    bool full = before->count >= kErrorTrailLimit && compilerMutation() != 1041;
    auto *next = static_cast<ErrorTrail *>(rt_new(before->header.desc, sizeof(ErrorTrail)));
    ErrorTrail *rest = const_cast<ErrorTrail *>(before);
    if (full && before->skipped > 0)
        rest = before->before; // one counting entry is enough
    keep(rest);
    next->before = rest;
    next->site = site; // a `string` is never null; a counting entry does not print it
    keep(next->site);
    next->count = full ? before->count : before->count + 1;
    next->skipped = full ? before->skipped + 1 : 0;
    return next;
}

// The places, the one that built the Error first.
void writePath(const ErrorTrail *trail, std::string &text) {
    const ErrorTrail *entries[kErrorTrailLimit + 1];
    int length = 0;
    for (; trail != nullptr && length <= kErrorTrailLimit; trail = trail->before)
        entries[length++] = trail;
    while (length > 0) {
        const ErrorTrail *entry = entries[--length];
        if (!text.empty())
            text += '\n';
        if (entry->skipped > 0)
            text += "... " + std::to_string(entry->skipped) + " more `?` not recorded";
        else
            text += stringBytes(entry->site);
    }
}

} // namespace

extern "C" {

int64_t rt_error_through(void *object, void *site) {
    stackHeadroom();
    const auto *error = static_cast<const ErrorObject *>(object);
    // mutation 1042: a `?` writes into the Error it was given
    if (compilerMutation() == 1042) {
        auto *same = static_cast<ErrorObject *>(object);
        same->stack = extended(same->stack, site);
        keep(object);
        return reinterpret_cast<int64_t>(object);
    }
    auto *copy =
        static_cast<ErrorObject *>(rt_new(error->header.desc, sizeof(ErrorObject)));
    copy->message = error->message;
    copy->type = error->type;
    copy->code = error->code;
    copy->cause = error->cause;
    copy->stack = nullptr;
    keep(copy->message);
    keep(copy->code);
    keep(copy->cause);
    copy->stack = extended(error->stack, site);
    return reinterpret_cast<int64_t>(copy);
}

void *rt_error_stack(void *object) {
    stackHeadroom();
    std::string text;
    writePath(static_cast<const ErrorObject *>(object)->stack, text);
    return makeString(text);
}

} // extern "C"

} // namespace saqut::rt
