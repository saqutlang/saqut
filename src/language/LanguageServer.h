// `saqut lsp`: the Language Server Protocol over stdin/stdout (DECISIONS.md K-136: it knows the
// program only through language/Analysis.h). One thread reads messages, the calling thread checks
// and answers.
#pragma once

#include "language/DiagnosticPublisher.h"
#include "language/Inbox.h"
#include "language/ProjectIndex.h"
#include "support/MessageStream.h"

namespace saqut::language {

// Serves until `exit` or the end of input; returns the exit code (0 only after `shutdown`).
// Output that other code writes to stdout is redirected to stderr.
int runLanguageServer();

class LanguageServer {
  public:
    LanguageServer(MessageStream &stream, Inbox &inbox);
    int run();

  private:
    void dispatch(const llvm::json::Object &message);
    void handleRequest(const llvm::json::Value &id, llvm::StringRef method,
                       const llvm::json::Object &params);
    void handleNotification(llvm::StringRef method, const llvm::json::Object &params);
    llvm::json::Value initialize(const llvm::json::Object &params);
    // The answer of a textDocument/* query.
    llvm::json::Value query(llvm::StringRef method, const llvm::json::Object &params);
    // The edits of `textDocument/formatting`; null when the document does not parse.
    llvm::json::Value formatting(const llvm::json::Object &params);

    // prepareRename and rename; `refusal` says why nothing can be renamed.
    llvm::json::Value rename(llvm::StringRef method, const llvm::json::Object &params,
                             std::string &refusal);

    llvm::json::Value completion(const Analysis &analysis, const frontend::SourceFile &file,
                                 const std::string &uri, size_t offset, char typed);
    llvm::json::Value codeActions(const llvm::json::Object &params, const Analysis &analysis,
                                  const frontend::SourceFile &file, const std::string &uri);
    // The workspace folders of `initialize`.
    void readRoots(const llvm::json::Object &params);

    void didOpen(const llvm::json::Object &params);
    void didChange(const llvm::json::Object &params);
    void didClose(const llvm::json::Object &params);
    void didChangeFolders(const llvm::json::Object &params);
    void flush();

    void reply(const llvm::json::Value &id, llvm::json::Value result);
    void replyError(const llvm::json::Value &id, int code, llvm::StringRef message);

    MessageStream &stream_;
    Inbox &inbox_;
    DocumentStore documents_;
    ProjectIndex project_;
    DiagnosticPublisher publisher_;
    std::vector<std::string> roots_; // the workspace folders
    bool initialized_ = false;
    bool shutdown_ = false;
    bool linkSupport_ = false;
};

} // namespace saqut::language
