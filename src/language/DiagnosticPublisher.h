// Checks the changed documents and keeps the editor's diagnostics equal to what the latest checks
// found: a file's list is the union over all open documents whose program contains it, and a file
// that no longer has any gets an empty list.
#pragma once

#include "language/DocumentStore.h"
#include "language/ProjectIndex.h"

#include <functional>
#include <set>

namespace saqut::language {

class DiagnosticPublisher {
  public:
    using Send = std::function<void(llvm::json::Value)>;
    // True when newer text is already waiting: what was just computed is stale.
    using Outdated = std::function<bool()>;

    DiagnosticPublisher(DocumentStore &documents, ProjectIndex &project, Send send)
        : documents_(documents), project_(project), send_(std::move(send)) {}

    // Checks every dirty document and publishes, unless outdated (then they are published by a
    // later call).
    void flush(const Outdated &outdated);
    bool pending() const;
    // Publishes again after a document was closed.
    void publish();

    // The URI of a file of a checked program.
    std::string uriOf(const frontend::SourceFile &file, bool isStandard) const;

  private:
    void check(Document &document);

    DocumentStore &documents_;
    ProjectIndex &project_; // an undefined name may be in a file that is not imported
    Send send_;
    std::map<std::string, std::string> published_; // uri -> the list last sent, serialized
    std::set<std::string> checked_;                // uris checked since the last publish
};

} // namespace saqut::language
