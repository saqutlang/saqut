// What the language server writes to stderr when a fatal signal ends it: the version, the signal,
// the message it was working on and the stack. The editor shows stderr in its Output window.
#pragma once

#include <llvm/Support/JSON.h>

namespace saqut::language {

// Once, at the start of `saqut lsp`; no other command installs these handlers.
void installCrashReport();

// The message about to be handled, kept as text so the signal handler only has to write it.
void rememberMessage(llvm::StringRef method, const llvm::json::Object *params);

// What the server does on its own between messages (no document is named then).
void rememberWork(llvm::StringRef work);

} // namespace saqut::language
