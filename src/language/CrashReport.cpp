// The handler calls only write(2), backtrace and backtrace_symbols_fd: nothing that allocates or
// takes a lock. The signal is raised again afterwards, so the process still dies of it.
#include "language/CrashReport.h"

#include <csignal>
#include <cstdio>
#include <cstring>
#include <execinfo.h>
#include <string>
#include <unistd.h>

namespace saqut::language {

namespace {

char gMessage[1024] = "nothing yet";
char gWork[64] = "";
// a stack overflow is a likely way to die: the handler needs a stack of its own
char gStack[1 << 16];

void write(const char *text) { (void)!::write(STDERR_FILENO, text, std::strlen(text)); }

const char *signalName(int number) {
    switch (number) {
    case SIGSEGV:
        return "SIGSEGV";
    case SIGABRT:
        return "SIGABRT";
    case SIGBUS:
        return "SIGBUS";
    case SIGILL:
        return "SIGILL";
    case SIGFPE:
        return "SIGFPE";
    }
    return "a signal";
}

void report(int number) {
    write("saqut lsp " SAQUT_VERSION " crashed: ");
    write(signalName(number));
    write("\nwhile handling: ");
    write(gMessage);
    write(gWork);
    write("\nstack:\n");
    void *frames[64];
    int count = ::backtrace(frames, 64);
    ::backtrace_symbols_fd(frames, count, STDERR_FILENO);
    ::raise(number); // SA_RESETHAND: the default action now
}

} // namespace

void installCrashReport() {
    void *frame[1];
    ::backtrace(frame, 1); // loads its library now, not inside the handler
    stack_t stack{};
    stack.ss_sp = gStack;
    stack.ss_size = sizeof gStack;
    ::sigaltstack(&stack, nullptr);
    struct sigaction action{};
    action.sa_handler = report;
    action.sa_flags = SA_ONSTACK | SA_RESETHAND | SA_NODEFER;
    for (int number : {SIGSEGV, SIGABRT, SIGBUS, SIGILL, SIGFPE})
        ::sigaction(number, &action, nullptr);
}

void rememberMessage(llvm::StringRef method, const llvm::json::Object *params) {
    std::string uri, place;
    if (params) {
        if (const llvm::json::Object *document = params->getObject("textDocument"))
            uri = document->getString("uri").value_or("").str();
        if (const llvm::json::Object *position = params->getObject("position"))
            place = ", line " + std::to_string(position->getInteger("line").value_or(0) + 1) +
                    " column " + std::to_string(position->getInteger("character").value_or(0) + 1);
    }
    std::snprintf(gMessage, sizeof gMessage, "%.*s %s%s", static_cast<int>(method.size()),
                  method.data(), uri.c_str(), place.c_str());
    gWork[0] = '\0';
}

void rememberWork(llvm::StringRef work) {
    std::snprintf(gWork, sizeof gWork, " (then: %.*s)", static_cast<int>(work.size()),
                  work.data());
}

} // namespace saqut::language
