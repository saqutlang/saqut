// saqut: the command line. The servers and the debugger's child take over the process; everything
// else is parsed (driver/CommandLine.h) and dispatched (driver/Commands.h). The tests are a
// separate binary, saqut-tests (tests/runner/).

#include "debugger/DebugAdapter.h"
#include "debugger/Debuggee.h"
#include "driver/CommandLine.h"
#include "driver/Commands.h"
#include "language/LanguageServer.h"

#include <cstring>

int main(int argc, char **argv) {
    using namespace saqut;
    if (argc >= 2 && !std::strcmp(argv[1], "lsp"))
        return language::runLanguageServer();
    if (argc >= 2 && !std::strcmp(argv[1], "dap"))
        return debugger::runDebugAdapter();
    if (int code = 0; debugger::runDebuggeeIfRequested(argc, argv, code))
        return code;
    driver::CommandLine line;
    if (auto code = driver::parseCommandLine(argc, argv, line))
        return *code;
    return driver::runCommand(line);
}
