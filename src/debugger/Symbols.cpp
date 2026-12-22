// Loading the debug information of the JIT code (Symbols.h).
#include "debugger/Symbols.h"

#include "driver/StandardLibrary.h"

#include <llvm/BinaryFormat/Dwarf.h>
#include <llvm/DebugInfo/DWARF/DWARFContext.h>
#include <llvm/Object/ObjectFile.h>
#include <llvm/Support/MemoryBuffer.h>

#include <algorithm>

namespace saqut::debugger {

namespace dwarf = llvm::dwarf;

namespace {

constexpr uint64_t kObjectLimit = uint64_t(1) << 30;
constexpr unsigned kRecordLimit = 1u << 20;

struct JitDescriptor {
    uint32_t version, action;
    uint64_t relevant, first;
};
struct JitEntry {
    uint64_t next, previous, file, size;
};

bool isStandardPath(const std::string &path) {
    if (path.rfind("std/", 0) != 0 || path.size() <= 8)
        return false;
    return driver::findStandardSource(path.substr(4, path.size() - 8)) != nullptr;
}

std::string shownName(const llvm::DWARFDie &die, llvm::DINameKind kind) {
    const char *name = die.getName(kind);
    return name != nullptr ? name : "";
}

// DW_OP_fbreg <signed LEB128>
bool frameOffsetOf(const llvm::DWARFDie &die, int64_t &offset) {
    auto value = die.find(dwarf::DW_AT_location);
    if (!value)
        return false;
    auto block = value->getAsBlock();
    if (!block || block->size() < 2 || (*block)[0] != dwarf::DW_OP_fbreg)
        return false;
    int64_t result = 0;
    unsigned shift = 0;
    for (size_t i = 1; i < block->size() && shift < 63; ++i, shift += 7) {
        uint8_t byte = (*block)[i];
        result |= static_cast<int64_t>(byte & 0x7F) << shift;
        if (byte & 0x80)
            continue;
        if ((byte & 0x40) != 0)
            result |= -(int64_t(1) << (shift + 7));
        offset = result;
        return true;
    }
    return false;
}

// Where the statements begin. Before them the prologue (line 0), the initial values of all
// variables (their declaration lines, in no useful order) and the safepoint of the function (its
// own line) carry lines too. `headerLine` is that line (0: not known): everything up to the
// safepoint is skipped. A function without one (a small leaf): the initial values end where a line
// goes back.
uint64_t bodyStart(const Function &function, unsigned headerLine) {
    std::vector<const LineRow *> rows;
    for (const LineRow &row : function.rows)
        if (row.line != 0)
            rows.push_back(&row);
    if (rows.empty())
        return function.low;
    for (size_t i = 0; headerLine != 0 && i < rows.size(); ++i) {
        if (rows[i]->line != headerLine)
            continue;
        while (i < rows.size() && rows[i]->line == headerLine)
            ++i;
        return rows[i < rows.size() ? i : 0]->address; // one line: nothing else
    }
    size_t start = 0;
    for (size_t i = 1; i < rows.size() && start == 0; ++i)
        if (rows[i]->line < rows[i - 1]->line)
            start = i;
    return rows[start]->address;
}

} // namespace

struct Symbols::Object {
    std::vector<char> bytes;
    std::unique_ptr<llvm::object::ObjectFile> file;
};

const LineRow *Function::rowAt(uint64_t address) const {
    auto after =
        std::upper_bound(rows.begin(), rows.end(), address,
                         [](uint64_t value, const LineRow &row) { return value < row.address; });
    while (after != rows.begin()) {
        --after;
        if (after->line != 0)
            return &*after;
    }
    return nullptr;
}

unsigned Function::lastLine() const {
    unsigned last = line;
    for (const LineRow &row : rows)
        if (row.file == file)
            last = std::max(last, row.line);
    return last;
}

Symbols::Symbols() = default;
Symbols::~Symbols() = default;

bool Symbols::load(const TracedProcess &process, uint64_t descriptor, std::string &error) {
    JitDescriptor header{};
    if (!process.read(descriptor, header) || header.version != 1) {
        error = "cannot read the generated code's debug information";
        return false;
    }
    uint64_t next = header.first;
    for (unsigned count = 0; next != 0 && count < kRecordLimit; ++count) {
        JitEntry entry{};
        if (!process.read(next, entry) || !loadObject(process, entry.file, entry.size, error))
            return false;
        next = entry.next;
    }
    std::sort(functions_.begin(), functions_.end(),
              [](const auto &a, const auto &b) { return a->low < b->low; });
    if (functions_.empty()) {
        error = "the generated code has no debug information";
        return false;
    }
    return true;
}

bool Symbols::loadObject(const TracedProcess &process, uint64_t address, uint64_t size,
                         std::string &error) {
    auto object = std::make_unique<Object>();
    if (size == 0 || size > kObjectLimit ||
        (object->bytes.resize(size), !process.read(address, object->bytes.data(), size))) {
        error = "cannot read a JIT object";
        return false;
    }
    llvm::MemoryBufferRef buffer(llvm::StringRef(object->bytes.data(), size), "jit");
    auto file = llvm::object::ObjectFile::createObjectFile(buffer);
    if (!file) {
        error = "cannot parse a JIT object: " + llvm::toString(file.takeError());
        return false;
    }
    object->file = std::move(*file);
    unsigned number = static_cast<unsigned>(objects_.size());
    auto context = llvm::DWARFContext::create(*object->file);
    for (unsigned unit = 0; unit < context->getNumCompileUnits(); ++unit)
        loadUnit(number, *context, unit);
    for (const llvm::object::SymbolRef &symbol : object->file->symbols()) {
        auto name = symbol.getName();
        if (!name) {
            llvm::consumeError(name.takeError());
            continue;
        }
        if (*name != "__saqut_debug")
            continue;
        if (auto where = symbol.getAddress())
            loadSection(process, *where);
        else
            llvm::consumeError(where.takeError());
    }
    objects_.push_back(std::move(object));
    return true;
}

unsigned Symbols::fileNumber(const std::string &path) {
    std::string clean = path.rfind("./", 0) == 0 ? path.substr(2) : path;
    auto found = std::find(paths_.begin(), paths_.end(), clean);
    if (found != paths_.end())
        return static_cast<unsigned>(found - paths_.begin());
    paths_.push_back(clean);
    return static_cast<unsigned>(paths_.size() - 1);
}

void Symbols::loadUnit(unsigned object, llvm::DWARFContext &context, unsigned unit) {
    llvm::DWARFUnit *compileUnit = context.getUnitAtIndex(unit);
    const llvm::DWARFDebugLine::LineTable *table = context.getLineTableForUnit(compileUnit);
    if (table == nullptr)
        return;
    std::vector<LineRow> rows;
    std::map<uint64_t, unsigned> files;
    for (const auto &row : table->Rows) {
        if (row.EndSequence)
            continue;
        auto found = files.find(row.File);
        if (found == files.end()) {
            std::string name;
            table->getFileNameByIndex(
                row.File, "", llvm::DILineInfoSpecifier::FileLineInfoKind::RelativeFilePath, name);
            found = files.emplace(row.File, fileNumber(name)).first;
        }
        rows.push_back({row.Address.Address, row.Line, row.Column, found->second, row.IsStmt != 0});
    }
    std::stable_sort(rows.begin(), rows.end(),
                     [](const LineRow &a, const LineRow &b) { return a.address < b.address; });
    // subprograms are children of the unit, of the namespace or (methods) of their class
    std::vector<llvm::DWARFDie> pending{compileUnit->getUnitDIE(false)};
    while (!pending.empty()) {
        llvm::DWARFDie die = pending.back();
        pending.pop_back();
        if (die.getTag() == dwarf::DW_TAG_subprogram)
            loadFunction(object, die, rows);
        else
            for (const llvm::DWARFDie &child : die.children())
                pending.push_back(child);
    }
}

void Symbols::loadFunction(unsigned object, const llvm::DWARFDie &die,
                           const std::vector<LineRow> &rows) {
    uint64_t low = 0, high = 0, section = 0;
    if (!die.getLowAndHighPC(low, high, section) || high <= low)
        return;
    auto function = std::make_unique<Function>();
    function->low = low;
    function->high = high;
    function->name = shownName(die, llvm::DINameKind::ShortName);
    function->linkage = shownName(die, llvm::DINameKind::LinkageName);
    auto first =
        std::lower_bound(rows.begin(), rows.end(), low,
                         [](const LineRow &row, uint64_t value) { return row.address < value; });
    for (auto it = first; it != rows.end() && it->address < high; ++it)
        function->rows.push_back(*it);
    // subprograms carry no declaration line: file and (until the source is read) line come from
    // the code; a function without any line (the JIT's entry) is left out
    for (const LineRow &row : function->rows)
        if (row.line != 0 && (function->line == 0 || row.line < function->line)) {
            function->file = row.file;
            function->line = row.line;
        }
    if (function->line == 0) {
        names_.emplace(low, function->name);
        return;
    }
    function->standard = isStandardPath(paths_[function->file]);
    function->body = bodyStart(*function, 0);
    for (const llvm::DWARFDie &child : die.children()) {
        bool parameter = child.getTag() == dwarf::DW_TAG_formal_parameter;
        if (!parameter && child.getTag() != dwarf::DW_TAG_variable)
            continue;
        LocalVariable variable;
        variable.name = shownName(child, llvm::DINameKind::ShortName);
        variable.type =
            types_.of(object, child.getAttributeValueAsReferencedDie(dwarf::DW_AT_type));
        variable.line = static_cast<unsigned>(child.getDeclLine());
        variable.parameter = parameter;
        if (!variable.name.empty() && frameOffsetOf(child, variable.frameOffset))
            function->variables.push_back(std::move(variable));
    }
    functions_.push_back(std::move(function));
}

// The type table of `.saqut_debug`: which descriptor belongs to which DWARF type.
void Symbols::loadSection(const TracedProcess &process, uint64_t address) {
    struct Header {
        char magic[8];
        uint32_t version, typeCount, functionCount, padding;
    } header{};
    struct Record {
        uint64_t dwarfName, languageKind, descriptor, irName;
    };
    if (!process.read(address, header) || header.version != 1 || header.typeCount > kRecordLimit)
        return;
    std::vector<Record> records(header.typeCount);
    if (!process.read(address + sizeof header, records.data(), records.size() * sizeof(Record)))
        return;
    for (const Record &record : records)
        descriptors_.emplace_back(record.descriptor, process.readText(record.dwarfName));
}

void Symbols::resolveDeclarations(const SourceIndex &sources) {
    for (const auto &function : functions_) {
        if (function->standard)
            continue;
        unsigned declared =
            sources.functionLine(paths_[function->file], function->line, function->lastLine());
        if (declared == 0)
            continue;
        function->line = declared;
        function->body = bodyStart(*function, declared);
        for (LocalVariable &variable : function->variables)
            if (variable.parameter)
                variable.line = declared;
    }
}

std::string Symbols::nameAt(uint64_t address) const {
    if (const Function *function = functionAt(address))
        return function->name;
    auto found = names_.find(address);
    return found == names_.end() ? std::string() : found->second;
}

std::string Symbols::typeNameOfDescriptor(uint64_t descriptor) const {
    for (const auto &[address, name] : descriptors_)
        if (address == descriptor)
            return name;
    return {};
}

const Function *Symbols::functionAt(uint64_t address) const {
    auto after = std::upper_bound(
        functions_.begin(), functions_.end(), address,
        [](uint64_t value, const auto &function) { return value < function->low; });
    if (after == functions_.begin())
        return nullptr;
    const Function *function = std::prev(after)->get();
    return address < function->high ? function : nullptr;
}

} // namespace saqut::debugger
