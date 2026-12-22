// CFI unwinding of native frames (NativeFrames.h).
#include "debugger/NativeFrames.h"

#include <llvm/DebugInfo/DWARF/DWARFDataExtractor.h>
#include <llvm/DebugInfo/DWARF/DWARFDebugFrame.h>
#include <llvm/DebugInfo/DWARF/LowLevel/DWARFUnwindTable.h>
#include <llvm/Object/ELFObjectFile.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace saqut::debugger {

namespace {

struct Segment {
    uint64_t offset, address, size;
};

struct Symbol {
    uint64_t address, size;
    std::string name;
};

bool registerValue(const TracedProcess &process, const llvm::dwarf::UnwindLocation &location,
                   uint64_t frame, const Registers &registers, uint64_t &value) {
    using llvm::dwarf::UnwindLocation;
    uint64_t result = 0;
    switch (location.getLocation()) {
    case UnwindLocation::CFAPlusOffset:
        result = frame + location.getOffset();
        break;
    case UnwindLocation::RegPlusOffset:
        if (location.getRegister() >= Registers::kCount)
            return false;
        result = registers.value[location.getRegister()] + location.getOffset();
        break;
    case UnwindLocation::Same:
    case UnwindLocation::Unspecified:
        return true;
    default:
        return false;
    }
    if (location.getDereference() && !process.read(result, result))
        return false;
    value = result;
    return true;
}

} // namespace

struct NativeFrames::Module {
    llvm::object::OwningBinary<llvm::object::ObjectFile> binary;
    std::unique_ptr<llvm::DWARFDebugFrame> frames;
    std::vector<const llvm::dwarf::FDE *> entries; // by start address
    std::vector<Segment> segments;
    std::vector<Symbol> symbols; // by address

    void load(const std::string &path);
    void loadSymbols(const llvm::object::ELFObjectFileBase &file);
    void loadFrames(const llvm::object::ELFObjectFileBase &file);
};

void NativeFrames::Module::loadSymbols(const llvm::object::ELFObjectFileBase &file) {
    auto add = [this](const llvm::object::ELFSymbolRef &symbol) {
        auto name = symbol.getName();
        auto address = symbol.getAddress();
        auto type = symbol.getType();
        if (name && address && type && *type == llvm::object::SymbolRef::ST_Function)
            symbols.push_back({*address, symbol.getSize(), name->str()});
        if (!name)
            llvm::consumeError(name.takeError());
        if (!address)
            llvm::consumeError(address.takeError());
        if (!type)
            llvm::consumeError(type.takeError());
    };
    for (const auto &symbol : file.symbols())
        add(symbol);
    for (const auto &symbol : file.getDynamicSymbolIterators())
        add(symbol);
    std::sort(symbols.begin(), symbols.end(),
              [](const Symbol &a, const Symbol &b) { return a.address < b.address; });
}

void NativeFrames::Module::loadFrames(const llvm::object::ELFObjectFileBase &file) {
    for (const auto &section : file.sections()) {
        auto name = section.getName();
        if (!name || *name != ".eh_frame") {
            if (!name)
                llvm::consumeError(name.takeError());
            continue;
        }
        auto contents = section.getContents();
        if (!contents) {
            llvm::consumeError(contents.takeError());
            return;
        }
        frames = std::make_unique<llvm::DWARFDebugFrame>(llvm::Triple::x86_64, true,
                                                         section.getAddress());
        llvm::DWARFDataExtractor data(*contents, true, 8);
        if (llvm::Error error = frames->parse(data)) {
            llvm::consumeError(std::move(error));
            return;
        }
        for (const auto &entry : frames->entries())
            if (const auto *description = llvm::dyn_cast<llvm::dwarf::FDE>(&entry))
                entries.push_back(description);
    }
    std::sort(entries.begin(), entries.end(), [](const auto *a, const auto *b) {
        return a->getInitialLocation() < b->getInitialLocation();
    });
}

void NativeFrames::Module::load(const std::string &path) {
    auto opened = llvm::object::ObjectFile::createObjectFile(path);
    if (!opened) {
        llvm::consumeError(opened.takeError());
        return;
    }
    binary = std::move(*opened);
    auto *file = llvm::dyn_cast<llvm::object::ELF64LEObjectFile>(binary.getBinary());
    if (file == nullptr)
        return;
    auto headers = file->getELFFile().program_headers();
    if (!headers) {
        llvm::consumeError(headers.takeError());
        return;
    }
    for (const auto &header : *headers)
        if (header.p_type == llvm::ELF::PT_LOAD)
            segments.push_back({header.p_offset, header.p_vaddr, header.p_filesz});
    loadSymbols(*file);
    loadFrames(*file);
}

NativeFrames::NativeFrames() = default;
NativeFrames::~NativeFrames() = default;

// Read when an address is in no known mapping: reading the map costs much more than a stop should,
// and the code of the program and its libraries does not move.
void NativeFrames::readMappings(const TracedProcess &process) {
    mappings_.clear();
    std::string name = "/proc/" + std::to_string(process.id()) + "/maps";
    std::FILE *file = std::fopen(name.c_str(), "r");
    if (file == nullptr)
        return;
    char line[4352];
    while (std::fgets(line, sizeof line, file) != nullptr) {
        unsigned long long low, high, offset;
        char permissions[8], path[4096] = "";
        if (std::sscanf(line, "%llx-%llx %7s %llx %*s %*s %4095[^\n]", &low, &high, permissions,
                        &offset, path) >= 4 &&
            permissions[2] == 'x' && path[0] == '/')
            mappings_.push_back({low, high, offset, path});
    }
    std::fclose(file);
}

// The module of the code at `address` and what to subtract to get its file addresses.
NativeFrames::Module *NativeFrames::moduleAt(uint64_t address, uint64_t &bias) {
    for (const Mapping &mapping : mappings_) {
        if (address < mapping.low || address >= mapping.high)
            continue;
        auto &module = modules_[mapping.path];
        if (module == nullptr) {
            module = std::make_unique<Module>();
            module->load(mapping.path);
        }
        for (const Segment &segment : module->segments)
            if (segment.offset < mapping.offset + (mapping.high - mapping.low) &&
                mapping.offset < segment.offset + segment.size) {
                bias = mapping.low - (segment.address + mapping.offset - segment.offset);
                return module.get();
            }
        return nullptr;
    }
    return nullptr;
}

bool NativeFrames::unwind(const TracedProcess &process, uint64_t address, Registers &registers) {
    uint64_t bias = 0;
    Module *module = moduleAt(address, bias);
    bool known = std::any_of(mappings_.begin(), mappings_.end(), [&](const Mapping &mapping) {
        return address >= mapping.low && address < mapping.high;
    });
    if (!known) {
        readMappings(process);
        module = moduleAt(address, bias);
    }
    if (module == nullptr || module->entries.empty())
        return false;
    uint64_t wanted = address - bias;
    auto after = std::upper_bound(
        module->entries.begin(), module->entries.end(), wanted,
        [](uint64_t value, const auto *entry) { return value < entry->getInitialLocation(); });
    if (after == module->entries.begin())
        return false;
    const llvm::dwarf::FDE *entry = *std::prev(after);
    if (wanted >= entry->getInitialLocation() + entry->getAddressRange())
        return false;
    auto table = llvm::dwarf::createUnwindTable(entry);
    if (!table) {
        llvm::consumeError(table.takeError());
        return false;
    }
    const llvm::dwarf::UnwindRow *row = nullptr;
    for (const llvm::dwarf::UnwindRow &candidate : *table)
        if (candidate.hasAddress() && candidate.getAddress() <= wanted)
            row = &candidate;
    uint64_t frame = 0;
    if (row == nullptr || !registerValue(process, row->getCFAValue(), 0, registers, frame))
        return false;
    Registers caller = registers;
    for (uint32_t number : row->getRegisterLocations().getRegisters()) {
        if (number >= Registers::kCount)
            continue;
        auto location = row->getRegisterLocations().getRegisterLocation(number);
        if (!registerValue(process, *location, frame, registers, caller.value[number]))
            return false;
    }
    caller.value[Registers::kStack] = frame;
    registers = caller;
    return true;
}

std::string NativeFrames::symbolAt(const TracedProcess &process, uint64_t address) {
    if (mappings_.empty())
        readMappings(process);
    uint64_t bias = 0;
    Module *module = moduleAt(address, bias);
    if (module == nullptr)
        return {};
    uint64_t wanted = address - bias;
    auto after = std::upper_bound(
        module->symbols.begin(), module->symbols.end(), wanted,
        [](uint64_t value, const Symbol &symbol) { return value < symbol.address; });
    if (after == module->symbols.begin())
        return {};
    const Symbol &symbol = *std::prev(after);
    return wanted < symbol.address + symbol.size ? symbol.name : std::string();
}

} // namespace saqut::debugger
