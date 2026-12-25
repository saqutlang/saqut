// The table of abandon.h: the resource list knows numbers, so each guard has one.
#include "runtime/abandon.h"

#include "runtime/resources.h"
#include "support/CompilerMutation.h"

#include <mutex>
#include <unordered_map>

namespace saqut::rt {

namespace {

struct Held {
    std::mutex lock;
    std::unordered_map<int64_t, std::shared_ptr<Abandonable>> byId;
    int64_t last = 0;
};
Held &held() { // never destroyed, like the other tables
    static Held *instance = new Held();
    return *instance;
}

std::shared_ptr<Abandonable> take(int64_t id) {
    std::lock_guard<std::mutex> lock(held().lock);
    auto found = held().byId.find(id);
    if (found == held().byId.end())
        return nullptr;
    std::shared_ptr<Abandonable> object = std::move(found->second);
    held().byId.erase(found);
    return object;
}

void abandonHeld(int64_t id) {
    if (std::shared_ptr<Abandonable> object = take(id))
        object->abandon();
}

} // namespace

AbandonGuard::AbandonGuard(std::shared_ptr<Abandonable> object) {
    {
        std::lock_guard<std::mutex> lock(held().lock);
        id_ = ++held().last;
        held().byId.emplace(id_, std::move(object));
    }
    // mutation 1023: what an unfinished call holds is not listed
    if (compilerMutation() != 1023)
        resourceOwn(abandonHeld, id_, nullptr);
}

AbandonGuard::~AbandonGuard() {
    resourceForget(abandonHeld, id_);
    take(id_);
}

} // namespace saqut::rt
