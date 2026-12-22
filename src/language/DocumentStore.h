// The documents the editor has open: their unsaved text, which every check reads instead of the
// disk, and what the latest check of each one found.
#pragma once

#include "language/Analysis.h"

#include <llvm/Support/JSON.h>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace saqut::language {

struct Document {
    std::string uri;  // as the editor spells it
    std::string path; // the path the check is started with
    std::string key;  // canonicalPath(path)
    std::string text;
    int64_t version = 0;
    bool dirty = true; // changed since `analysis`

    std::unique_ptr<Analysis> analysis;
    std::map<std::string, std::vector<llvm::json::Value>> reported; // uri -> diagnostics
    std::set<std::string> dependencies; // canonical paths of the loaded user files
    bool importFailed = false;          // a missing file may appear later
};

// Applies one `contentChanges` element (with or without a range) to `text`; false when it is
// malformed.
bool applyContentChange(std::string &text, const llvm::json::Value &change);

class DocumentStore {
  public:
    Document &open(const std::string &uri, std::string text, int64_t version);
    void close(const std::string &uri) { documents_.erase(uri); }
    Document *find(const std::string &uri);
    Document *findByKey(const std::string &key);
    std::map<std::string, Document> &all() { return documents_; }

    // Marks every document whose program contains the file with this key.
    void markDependents(const std::string &key);
    void markAll();

  private:
    std::map<std::string, Document> documents_;
    size_t untitled_ = 0;
};

} // namespace saqut::language
