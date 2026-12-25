// The table of sources.h.
#include "runtime/sources.h"

#include "runtime/resources.h"

#include <mutex>
#include <unordered_map>

namespace saqut::rt {

namespace {

struct Sources {
    std::mutex lock;
    std::unordered_map<int64_t, ChannelSource *> byId;
    int64_t last = 0;
};
Sources &sources() { // never destroyed, like the other tables
    static Sources *instance = new Sources();
    return *instance;
}

} // namespace

int64_t sourceAdd(ChannelSource *source) {
    std::lock_guard<std::mutex> lock(sources().lock);
    int64_t id = ++sources().last;
    sources().byId[id] = source;
    return id;
}

void sourceRemove(int64_t id) {
    resourceForget(sourceStop, id);
    std::lock_guard<std::mutex> lock(sources().lock);
    sources().byId.erase(id);
}

void sourceStop(int64_t id) {
    std::lock_guard<std::mutex> lock(sources().lock);
    if (auto found = sources().byId.find(id); found != sources().byId.end())
        found->second->stop();
}

} // namespace saqut::rt
