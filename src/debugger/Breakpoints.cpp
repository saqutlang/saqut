// Inserting and removing breakpoint bytes (Breakpoints.h).
#include "debugger/Breakpoints.h"
#include "support/CompilerMutation.h"

namespace saqut::debugger {

Site *Breakpoints::insert(uint64_t address) {
    auto found = sites_.find(address);
    if (found != sites_.end())
        return &found->second;
    Site site;
    if (!process_.writeByte(address, kBreakpointByte, &site.original))
        return nullptr;
    return &sites_.emplace(address, std::move(site)).first->second;
}

const Site *Breakpoints::find(uint64_t address) const {
    auto found = sites_.find(address);
    return found == sites_.end() ? nullptr : &found->second;
}

void Breakpoints::removeUnused() {
    for (auto it = sites_.begin(); it != sites_.end();) {
        if (!it->second.unused()) {
            ++it;
            continue;
        }
        if (compilerMutation() != 290) // mutation 290: the replaced byte is not put back
            process_.writeByte(it->first, it->second.original, nullptr);
        it = sites_.erase(it);
    }
}

void Breakpoints::removeUser(int id) {
    for (auto &[address, site] : sites_)
        site.breakpoints.erase(id);
    removeUnused();
}

void Breakpoints::clearStep() {
    for (auto &[address, site] : sites_)
        site.step = compilerMutation() == 293 && site.step; // mutation 293: step sites stay
    removeUnused();
}

void Breakpoints::stepPast(pid_t thread) {
    Registers registers;
    if (!readRegisters(thread, registers))
        return;
    const Site *site = find(registers.pc());
    if (site == nullptr)
        return;
    uint64_t address = registers.pc();
    process_.writeByte(address, site->original, nullptr);
    process_.stepThread(thread);
    if (process_.alive())
        process_.writeByte(address, kBreakpointByte, nullptr);
}

} // namespace saqut::debugger
