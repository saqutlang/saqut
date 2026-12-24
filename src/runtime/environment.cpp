// The copy of the environment (environment.h).
#include "runtime/environment.h"

#include <algorithm>
#include <mutex>
#include <unistd.h>

namespace saqut::rt {

namespace {

struct Environment {
    std::mutex lock;
    std::vector<std::string> entries; // "name=value", in the order the program got them
    Environment() {
        for (char **entry = environ; entry != nullptr && *entry != nullptr; ++entry)
            entries.emplace_back(*entry);
    }
    std::vector<std::string>::iterator find(std::string_view name) {
        return std::find_if(entries.begin(), entries.end(), [&](const std::string &entry) {
            return entry.size() > name.size() && entry[name.size()] == '=' &&
                   entry.compare(0, name.size(), name) == 0;
        });
    }
};

Environment &environment() { // never destroyed: other threads may still ask while the program ends
    static Environment *instance = new Environment();
    return *instance;
}

} // namespace

std::optional<std::string> environmentValue(std::string_view name) {
    std::lock_guard<std::mutex> lock(environment().lock);
    auto found = environment().find(name);
    if (found == environment().entries.end())
        return std::nullopt;
    return found->substr(name.size() + 1);
}

void setEnvironmentValue(std::string_view name, std::string_view value) {
    std::string entry = std::string(name) + "=" + std::string(value);
    std::lock_guard<std::mutex> lock(environment().lock);
    auto found = environment().find(name);
    if (found == environment().entries.end())
        environment().entries.push_back(std::move(entry));
    else
        *found = std::move(entry);
}

void removeEnvironmentValue(std::string_view name) {
    std::lock_guard<std::mutex> lock(environment().lock);
    // a program can be started with the same name twice: all of them go
    for (auto found = environment().find(name); found != environment().entries.end();
         found = environment().find(name))
        environment().entries.erase(found);
}

std::vector<std::string> environmentSnapshot() {
    std::lock_guard<std::mutex> lock(environment().lock);
    return environment().entries;
}

} // namespace saqut::rt
