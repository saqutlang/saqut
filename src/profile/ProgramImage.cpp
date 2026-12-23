// Symbols, inline chains and code bytes of the profiled executable (profile/ProgramImage.h).
#include "profile/ProgramImage.h"

#include "support/CompilerMutation.h"

#include <llvm/DebugInfo/DWARF/DWARFContext.h>
#include <llvm/Demangle/Demangle.h>
#include <llvm/Object/ELFObjectFile.h>
#include <llvm/Object/ObjectFile.h>

#include <algorithm>
#include <filesystem>

namespace saqut::profile {

namespace {

struct Symbol {
    uint64_t address = 0;
    uint64_t size = 0;
    std::string name;
};

// "saqut::rt::(anonymous namespace)::sweep(Page*)" -> "saqut::rt::sweep"
std::string plainName(llvm::StringRef mangled) {
    std::string name = llvm::demangle(mangled.str());
    const std::string anonymous = "(anonymous namespace)::";
    for (size_t at; (at = name.find(anonymous)) != std::string::npos;)
        name.erase(at, anonymous.size());
    name = name.substr(0, name.find('('));
    name = name.substr(0, name.find(" [clone"));
    // GCC splits and specializes functions; a C name keeps the mark as part of the symbol
    // ("allocString.part.0", "rt_channel_send.cold") where a mangled one loses it above
    for (const char *mark : {".cold", ".part.", ".isra.", ".constprop.", ".lto_priv."})
        name = name.substr(0, name.find(mark));
    return name;
}

bool isRuntimeName(const std::string &name) {
    llvm::StringRef ref(name);
    return ref.starts_with("rt_") || ref.starts_with("saqut::") || ref.starts_with("print_") ||
           ref.starts_with("void saqut::");
}

std::string canonical(const std::string &path) {
    std::error_code failed;
    auto full = std::filesystem::weakly_canonical(std::filesystem::absolute(path), failed);
    return failed ? path : full.string();
}

} // namespace

struct ProgramImage::Impl {
    llvm::object::OwningBinary<llvm::object::ObjectFile> binary;
    std::unique_ptr<llvm::DWARFContext> dwarf;
    std::vector<Symbol> symbols; // by address
    llvm::StringRef text;
    uint64_t textAddress = 0;
    std::set<std::string> userFiles;

    void readSymbols() {
        for (const auto &symbol : binary.getBinary()->symbols()) {
            auto type = symbol.getType();
            auto address = symbol.getAddress();
            auto name = symbol.getName();
            if (!type || !address || !name || *type != llvm::object::SymbolRef::ST_Function)
                continue;
            uint64_t size = llvm::object::ELFSymbolRef(symbol).getSize();
            symbols.push_back({*address, size, name->str()});
        }
        std::sort(symbols.begin(), symbols.end(),
                  [](const Symbol &a, const Symbol &b) { return a.address < b.address; });
    }

    void readText() {
        for (const auto &section : binary.getBinary()->sections()) {
            auto name = section.getName();
            if (!name || *name != ".text")
                continue;
            if (auto contents = section.getContents()) {
                text = *contents;
                textAddress = section.getAddress();
            }
        }
    }

    const Symbol *symbolAt(uint64_t address) const {
        auto after =
            std::upper_bound(symbols.begin(), symbols.end(), address,
                             [](uint64_t at, const Symbol &symbol) { return at < symbol.address; });
        if (after == symbols.begin())
            return nullptr;
        const Symbol &symbol = *(after - 1);
        // the start files and hand written assembly have symbols without a size
        bool inside =
            symbol.size == 0 ? after != symbols.end() : address - symbol.address < symbol.size;
        return inside ? &symbol : nullptr;
    }

    // A function with line information: the user's, the library's or the compiler's.
    Frame debugFrame(const llvm::DILineInfo &info) const {
        Frame frame;
        frame.name = info.FunctionName;
        frame.line = info.StartLine;
        if (info.StartLine == 0) {
            frame.kind = FrameKind::Generated;
        } else if (userFiles.count(canonical(info.FileName))) {
            frame.kind = FrameKind::User;
            frame.file = canonical(info.FileName);
        } else {
            frame.kind = FrameKind::Standard;
        }
        return frame;
    }

    std::vector<Frame> resolve(uint64_t address) const {
        const Symbol *symbol = symbolAt(address);
        std::vector<Frame> frames;
        llvm::DILineInfoSpecifier wanted(
            llvm::DILineInfoSpecifier::FileLineInfoKind::AbsoluteFilePath,
            llvm::DILineInfoSpecifier::FunctionNameKind::ShortName);
        llvm::DIInliningInfo chain = dwarf->getInliningInfoForAddress(
            {address, llvm::object::SectionedAddress::UndefSection}, wanted);
        // mutation 516: only the outermost function of an inline chain
        uint32_t first = compilerMutation() == 516 && chain.getNumberOfFrames()
                             ? chain.getNumberOfFrames() - 1
                             : 0;
        for (uint32_t i = first; i < chain.getNumberOfFrames(); ++i)
            if (chain.getFrame(i).FunctionName != llvm::DILineInfo::BadString)
                frames.push_back(debugFrame(chain.getFrame(i)));
        if (!frames.empty() || !symbol)
            return frames;
        Frame frame;
        frame.name = plainName(symbol->name);
        if (llvm::StringRef(frame.name).starts_with("drop."))
            frame.kind = FrameKind::Generated;
        else if (isRuntimeName(frame.name))
            frame.kind = FrameKind::Runtime;
        frames.push_back(frame);
        return frames;
    }
};

std::unique_ptr<ProgramImage> ProgramImage::open(const std::string &path,
                                                 const std::vector<std::string> &userFiles,
                                                 std::string &error) {
    auto binary = llvm::object::ObjectFile::createObjectFile(path);
    if (!binary) {
        error = llvm::toString(binary.takeError());
        return nullptr;
    }
    auto impl = std::make_unique<Impl>();
    impl->binary = std::move(*binary);
    impl->dwarf = llvm::DWARFContext::create(*impl->binary.getBinary());
    impl->readSymbols();
    impl->readText();
    for (const std::string &file : userFiles)
        impl->userFiles.insert(canonical(file));
    return std::unique_ptr<ProgramImage>(new ProgramImage(std::move(impl)));
}

ProgramImage::ProgramImage(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
ProgramImage::~ProgramImage() = default;

const std::vector<Frame> &ProgramImage::frames(uint64_t address) {
    auto [at, added] = cache_.try_emplace(address);
    if (added)
        at->second = impl_->resolve(address);
    return at->second;
}

bool ProgramImage::followsCall(uint64_t address) const {
    uint64_t offset = address - impl_->textAddress;
    if (address < impl_->textAddress || offset > impl_->text.size())
        return false;
    auto byte = [&](uint64_t back) -> int {
        return offset >= back ? static_cast<unsigned char>(impl_->text[offset - back]) : -1;
    };
    // call rel32; call *register; call *memory with no, a byte or a word displacement
    return byte(5) == 0xE8 || (byte(2) == 0xFF && (byte(1) & 0xF8) == 0xD0) ||
           (byte(2) == 0xFF && (byte(1) & 0xF8) == 0x10) ||
           (byte(3) == 0xFF && (byte(2) & 0xF8) == 0x50) || (byte(6) == 0xFF && byte(5) == 0x15) ||
           (byte(6) == 0xFF && (byte(5) & 0xF8) == 0x90);
}

} // namespace saqut::profile
