// The list of owned handles (resources.h).
#include "runtime/resources.h"

#include "runtime/isolate.h"
#include "support/CompilerMutation.h"

#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace saqut::rt {

namespace {

using Key = std::pair<ResourceCloser, int64_t>;

struct Entry {
    Memory *owner = nullptr; // null: sent and not claimed (in a channel, a mutex)
    int64_t order = 0;       // of the opening: the newest is closed first
    const ObjHeader *carrier = nullptr;
    const TypeDesc *desc = nullptr; // of the carrier
};

struct Registry {
    std::mutex lock;
    std::map<Key, Entry> entries;
    std::unordered_map<Memory *, std::map<int64_t, Key>> owned;
    std::unordered_map<const ObjHeader *, Key> carriers;
    // the struct types whose number alone carries the entry
    std::unordered_map<const TypeDesc *, ResourceCloser> numbered;
    std::unordered_map<const ObjHeader *, std::vector<Key>> sent; // by the root of the message
    int64_t last = 0;
    std::atomic<size_t> listed{0};
};

Registry &registry() { // never destroyed: other threads may still use it while the program ends
    static Registry *instance = new Registry();
    return *instance;
}

int64_t handleIn(const ObjHeader *carrier) {
    int64_t handle;
    std::memcpy(&handle, reinterpret_cast<const char *>(carrier) + carrier->desc->fields[0].offset,
                sizeof handle);
    return handle;
}

// Under the lock.
void unown(Registry &all, Entry &entry) {
    if (!entry.owner)
        return;
    auto list = all.owned.find(entry.owner);
    list->second.erase(entry.order);
    if (list->second.empty())
        all.owned.erase(list);
    entry.owner = nullptr;
}

void give(Registry &all, const Key &key, Entry &entry, Memory *owner) {
    unown(all, entry);
    entry.owner = owner;
    all.owned[owner].emplace(entry.order, key);
}

void erase(Registry &all, std::map<Key, Entry>::iterator found) {
    unown(all, found->second);
    auto carrier = all.carriers.find(found->second.carrier);
    if (carrier != all.carriers.end() && carrier->second == found->first)
        all.carriers.erase(carrier);
    all.entries.erase(found);
    all.listed.store(all.entries.size(), std::memory_order_relaxed);
}

// Under the lock. The entry `node` carries, or null: a copy of the struct carries nothing, and an
// address that has been given to another value is told apart by its type and number.
std::map<Key, Entry>::iterator carried(Registry &all, const ObjHeader *node) {
    // mutation 1095: only the struct the handle was listed with takes it along
    if (auto numbered = all.numbered.find(node->desc);
        numbered != all.numbered.end() && compilerMutation() != 1095) {
        auto found = all.entries.find({numbered->second, handleIn(node)});
        // only the owner gives it away: a thread with a copy does not. Mutation 1096: anyone does
        if (found == all.entries.end() ||
            (found->second.owner != currentMemory() && compilerMutation() != 1096))
            return all.entries.end();
        return found;
    }
    auto carrier = all.carriers.find(node);
    if (carrier == all.carriers.end())
        return all.entries.end();
    auto found = all.entries.find(carrier->second);
    if (found == all.entries.end() || found->second.desc != node->desc ||
        handleIn(node) != found->first.second)
        return all.entries.end();
    return found;
}

} // namespace

bool resourcesListed() { return registry().listed.load(std::memory_order_relaxed) != 0; }

void resourceOwn(ResourceCloser close, int64_t handle, const ObjHeader *carrier) {
    Memory *owner = currentMemory();
    Registry &all = registry();
    std::lock_guard<std::mutex> lock(all.lock);
    Key key{close, handle};
    if (auto old = all.entries.find(key); old != all.entries.end())
        erase(all, old);
    Entry &entry = all.entries[key];
    entry.order = ++all.last;
    if (carrier) {
        entry.carrier = carrier;
        entry.desc = carrier->desc;
        all.carriers[carrier] = key;
    }
    give(all, key, entry, owner);
    all.listed.store(all.entries.size(), std::memory_order_relaxed);
}

void resourceOwnNumbered(ResourceCloser close, int64_t handle, const TypeDesc *desc) {
    resourceOwn(close, handle, nullptr);
    Registry &all = registry();
    std::lock_guard<std::mutex> lock(all.lock);
    all.numbered[desc] = close;
}

void resourceOpened(ResourceCloser close, int64_t handle) {
    // mutation 1022: it is listed only when a std struct takes it
    if (compilerMutation() != 1022)
        resourceOwn(close, handle, nullptr);
}

void resourceForget(ResourceCloser close, int64_t handle) {
    if (!resourcesListed())
        return;
    Registry &all = registry();
    std::lock_guard<std::mutex> lock(all.lock);
    if (auto found = all.entries.find({close, handle}); found != all.entries.end())
        erase(all, found);
}

void resourceSend(const ObjHeader *root, const std::vector<const ObjHeader *> &nodes) {
    Registry &all = registry();
    std::lock_guard<std::mutex> lock(all.lock);
    all.sent.erase(root); // of an earlier message at this address that nobody received
    std::vector<Key> keys;
    for (const ObjHeader *node : nodes)
        if (auto found = carried(all, node); found != all.entries.end()) {
            if (compilerMutation() != 1004) // mutation 1004: a moved handle stays the sender's
                unown(all, found->second);
            keys.push_back(found->first);
        }
    if (!keys.empty())
        all.sent.emplace(root, std::move(keys));
}

void resourceClaim(const ObjHeader *root, Memory *receiver) {
    Registry &all = registry();
    std::lock_guard<std::mutex> lock(all.lock);
    auto message = all.sent.find(root);
    if (message == all.sent.end())
        return;
    for (const Key &key : message->second) {
        auto found = all.entries.find(key);
        // mutation 1005: what is received is nobody's
        if (found != all.entries.end() && compilerMutation() != 1005)
            give(all, key, found->second, receiver);
    }
    all.sent.erase(message);
}

void resourceCloseAll(Memory *owner) {
    // one at a time: a closer may close others, and may park
    while (resourcesListed()) {
        Key next;
        {
            Registry &all = registry();
            std::lock_guard<std::mutex> lock(all.lock);
            auto list = all.owned.find(owner);
            if (list == all.owned.end())
                return;
            // mutation 1007: the oldest is closed first
            next = compilerMutation() == 1007 ? list->second.begin()->second
                                              : list->second.rbegin()->second;
            erase(all, all.entries.find(next));
        }
        next.first(next.second);
    }
}

void resourceDisown(Memory *owner) {
    if (!resourcesListed())
        return;
    Registry &all = registry();
    std::lock_guard<std::mutex> lock(all.lock);
    auto list = all.owned.find(owner);
    if (list == all.owned.end())
        return;
    std::vector<Key> keys;
    for (const auto &[order, key] : list->second)
        keys.push_back(key);
    for (const Key &key : keys)
        erase(all, all.entries.find(key));
}

} // namespace saqut::rt
