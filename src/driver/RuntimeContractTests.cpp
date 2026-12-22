// Checks of what HeavyIR promises the runtime: the layout of the generated type descriptors, the
// detector of a corrupt one and the ownership table of the documentation.
#include "driver/HirTests.h"

#include "driver/HirDriver.h"
#include "driver/HirSource.h"
#include "heavyir/Parser.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/rt.h"

#include <cstring>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace saqut::driver {

namespace {

const char *kDescriptorProgram = R"(
obj Node { val: i64, next: opt<Node> }
obj Item { key: i64, id: u32 }
struct Pair { name: string, score: f64 }
obj Holder { p: Pair, items: array<Item> }
func i64 @main() {
  ret i64 0
}
func void @use(Node %n, Item %i, Holder %h) {
  %a = array_new Item 1
  release array<Item> %a
  ret void
}
)";

struct Descriptors {
    const rt::TypeDesc *node, *item, *pair, *holder, *array;
};

// Each returns the first thing that is wrong, or null.
const char *wrongNode(const Descriptors &d) {
    const rt::TypeDesc *node = d.node;
    if (!(node->version == rt::TYPEDESC_VERSION && node->kind == rt::KIND_OBJ &&
          std::string(node->name) == "Node"))
        return "Node header";
    if (!(node->size == 32 && node->fieldCount == 2))
        return "Node size/field count";
    const auto &value = node->fields[0], &next = node->fields[1];
    if (!(std::string(value.name) == "val" && value.offset == 16 && value.code == rt::CODE_I64 &&
          value.flags == 0 && value.type == nullptr))
        return "Node.val";
    if (!(std::string(next.name) == "next" && next.offset == 24 && next.code == rt::CODE_OPT &&
          next.flags == (rt::FIELD_OWNED_REF | rt::FIELD_NULLABLE) && next.type == node))
        return "Node.next (self reference)";
    if (node->drop == nullptr)
        return "Node drop (has a reference field)";
    return nullptr;
}

const char *wrongOthers(const Descriptors &d) {
    const rt::TypeDesc *item = d.item, *pair = d.pair, *holder = d.holder, *array = d.array;
    if (!(item->drop == nullptr && item->fields[1].code == rt::CODE_U32 && item->size == 32))
        return "Item (no references: drop is null)";
    if (!(pair->kind == rt::KIND_STRUCT && pair->size == 16 &&
          pair->fields[0].code == rt::CODE_REF &&
          std::string(pair->fields[0].type->name) == "string" &&
          pair->fields[0].type->kind == rt::KIND_STRING && pair->fields[1].code == rt::CODE_F64 &&
          pair->fields[1].offset == 8))
        return "Pair (value struct)";
    if (!(holder->fields[0].code == rt::CODE_STRUCT && holder->fields[0].type == pair &&
          holder->fields[0].flags == rt::FIELD_HAS_REFS && holder->fields[1].type == array &&
          holder->drop))
        return "Holder";
    if (!(array->kind == rt::KIND_ARRAY && array->elem == item && array->elemCode == rt::CODE_REF &&
          array->elemSize == 8 && array->size == 40 && array->drop != nullptr &&
          std::string(array->name) == "array<Item>"))
        return "array<Item>";
    return nullptr;
}

// Do the generated descs have the layout the runtime expects?
void checkDescriptorContents(const backend::JitOptions &options, TestReport &report) {
    hir::ParseOptions parseOptions;
    std::string parseError, jitError;
    auto module = hir::parse(kDescriptorProgram, parseOptions, parseError);
    auto lowered = module ? lowerChecked(*module, parseError) : nullptr;
    auto jit = lowered ? backend::Jit::create(options, jitError) : nullptr;
    bool ok = jit != nullptr;
    for (auto &[name, address] : rt::symbols())
        if (ok)
            ok = jit->defineHost(name, address, jitError);
    if (ok)
        ok = jit->add(*lowered, jitError);
    auto get = [&](const char *name) {
        return ok ? static_cast<const rt::TypeDesc *>(jit->lookup(name, jitError)) : nullptr;
    };
    Descriptors found{get("desc.Node"), get("desc.Item"), get("desc.Pair"), get("desc.Holder"),
                      get("desc.array.Item_")};
    const char *wrong = "desc symbols not found";
    if (found.node && found.item && found.pair && found.holder && found.array) {
        wrong = wrongNode(found);
        if (!wrong)
            wrong = wrongOthers(found);
    }
    std::string why = wrong ? wrong : "";
    report.check(why.empty(), "type descriptor contents", why + " " + parseError + jitError);
}

// The desc detector itself: a corrupt header must be caught (exit 102)
void checkCorruptDescriptor(TestReport &report) {
    std::fflush(stdout);
    pid_t child = fork();
    if (child == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        dup2(devnull, 2);
        rt::setDebugChecks(true);
        static const rt::TypeDesc bad = {99, rt::KIND_OBJ, "corrupt", 16, nullptr, nullptr, 0,
                                         0,  nullptr,      0};
        decltype(&rt::rt_new) rtNew = nullptr;
        for (auto &[name, address] : rt::symbols())
            if (!std::strcmp(name, "rt_new"))
                rtNew = reinterpret_cast<decltype(&rt::rt_new)>(address);
        rtNew(&bad, 16);
        _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    report.check(WIFEXITED(status) && WEXITSTATUS(status) == 102,
                 "desc detector catches a corrupt version",
                 "exit " + std::to_string(WIFEXITED(status) ? WEXITSTATUS(status) : -1));
}

// A module that fails verification after rc-opt must stop the process before it can run.
void checkRcOptStops(TestReport &report) {
    std::fflush(stdout);
    pid_t child = fork();
    if (child == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        dup2(devnull, 2);
        std::string parseError;
        auto broken = hir::parse(
            "func void @main() {\n  call_runtime void @rt_not_registered()\n  ret void\n}\n", {},
            parseError);
        if (!broken)
            _exit(2);
        backend::JitOptions optimizing;
        optimizing.optLevel = 2;
        applyRcOpt(*broken, optimizing);
        _exit(0); // applyRcOpt returned: the broken module would run
    }
    int status = 0;
    waitpid(child, &status, 0);
    report.check(WIFEXITED(status) && WEXITSTATUS(status) == 1,
                 "a failed verification after rc-opt stops",
                 "exit " + std::to_string(WIFEXITED(status) ? WEXITSTATUS(status) : -1));
}

// invariant: every HeavyIR instruction must have a row in the docs/heavyir-ownership.md table
void checkOwnershipTable(const std::filesystem::path &root, TestReport &report) {
    std::string document;
    bool have = readFile((root / "docs" / "heavyir-ownership.md").string(), document);
    std::string missing;
    for (unsigned k = 0; k < hir::OP_COUNT; ++k) {
        std::string row = std::string("| `") + hir::opName(static_cast<hir::Op>(k)) + "` |";
        bool found =
            have && (document.compare(0, row.size() - 1, row.substr(0, row.size() - 1)) == 0 ||
                     document.find("\n" + row) != std::string::npos);
        if (!found)
            missing += std::string(" ") + hir::opName(static_cast<hir::Op>(k));
    }
    report.check(have && missing.empty(),
                 "the ownership table covers every instruction (docs/heavyir-ownership.md)",
                 have ? "instructions with no row in the table:" + missing
                      : "docs/heavyir-ownership.md could not be read");
}

} // namespace

void runRuntimeContractTests(const backend::JitOptions &options, const std::filesystem::path &root,
                             TestReport &report) {
    checkDescriptorContents(options, report);
    checkCorruptDescriptor(report);
    checkRcOptStops(report);
    checkOwnershipTable(root, report);
}

} // namespace saqut::driver
