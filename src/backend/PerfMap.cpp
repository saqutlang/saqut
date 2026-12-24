// The perf map of the JIT code (backend/PerfMap.h).
#include "backend/PerfMap.h"

#include "support/CompilerMutation.h"

#include <llvm/ExecutionEngine/JITLink/JITLink.h>
#include <llvm/ExecutionEngine/Orc/ObjectLinkingLayer.h>

#include <cerrno>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace saqut::backend {

namespace {

class PerfMapPlugin : public llvm::orc::ObjectLinkingLayer::Plugin {
  public:
    PerfMapPlugin(int descriptor, SourceNames names)
        : descriptor_(descriptor), names_(std::move(names)) {}
    ~PerfMapPlugin() override { close(descriptor_); }

    void modifyPassConfig(llvm::orc::MaterializationResponsibility &, llvm::jitlink::LinkGraph &,
                          llvm::jitlink::PassConfiguration &passes) override {
        passes.PostAllocationPasses.push_back([this](llvm::jitlink::LinkGraph &graph) {
            write(graph);
            return llvm::Error::success();
        });
    }
    llvm::Error notifyFailed(llvm::orc::MaterializationResponsibility &) override {
        return llvm::Error::success();
    }
    llvm::Error notifyRemovingResources(llvm::orc::JITDylib &, llvm::orc::ResourceKey) override {
        return llvm::Error::success();
    }
    void notifyTransferringResources(llvm::orc::JITDylib &, llvm::orc::ResourceKey,
                                     llvm::orc::ResourceKey) override {}

  private:
    void write(llvm::jitlink::LinkGraph &graph) {
        std::string lines;
        for (const llvm::jitlink::Symbol *symbol : graph.defined_symbols()) {
            if (!symbol->isCallable() || !symbol->hasName() || symbol->getSize() == 0)
                continue;
            std::string name = (*symbol->getName()).str();
            auto source = names_.find(name);
            // mutation 926: the map holds the symbol names, not the names of the source
            if (source != names_.end() && compilerMutation() != 926)
                name = source->second;
            char range[48];
            std::snprintf(range, sizeof range, "%" PRIx64 " %" PRIx64 " ",
                          symbol->getAddress().getValue(),
                          static_cast<uint64_t>(symbol->getSize()));
            lines += range + name + "\n";
        }
        // perf only loses names when this fails: nothing to report in the middle of a program
        if (::write(descriptor_, lines.data(), lines.size()) < 0)
            return;
    }

    int descriptor_;
    SourceNames names_;
};

} // namespace

void writePerfMap(llvm::orc::LLJIT &jit, const SourceNames &names) {
    std::string path = "/tmp/perf-" + std::to_string(getpid()) + ".map";
    auto *layer = llvm::dyn_cast<llvm::orc::ObjectLinkingLayer>(&jit.getObjLinkingLayer());
    if (layer == nullptr) {
        std::fprintf(stderr, "saqut: warning: cannot write %s: not supported on this machine\n",
                     path.c_str());
        return;
    }
    // /tmp is shared: a file or a link that is already there is never written through
    int flags = O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC;
    // mutation 927: an existing file (or the file a link points to) is overwritten
    if (compilerMutation() == 927)
        flags = O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC;
    int descriptor = open(path.c_str(), flags, 0600);
    if (descriptor < 0) {
        std::fprintf(stderr, "saqut: warning: cannot write %s: %s\n", path.c_str(),
                     std::strerror(errno));
        return;
    }
    layer->addPlugin(std::make_shared<PerfMapPlugin>(descriptor, names));
}

} // namespace saqut::backend
