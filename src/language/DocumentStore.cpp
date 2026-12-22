#include "language/DocumentStore.h"

#include "language/Positions.h"
#include "language/Uri.h"

namespace saqut::language {

namespace {

std::optional<Position> readPosition(const llvm::json::Object *object) {
    if (!object)
        return std::nullopt;
    std::optional<int64_t> line = object->getInteger("line");
    std::optional<int64_t> character = object->getInteger("character");
    if (!line || !character || *line < 0 || *character < 0 || *line > UINT32_MAX ||
        *character > UINT32_MAX)
        return std::nullopt;
    return Position{static_cast<uint32_t>(*line), static_cast<uint32_t>(*character)};
}

} // namespace

bool applyContentChange(std::string &text, const llvm::json::Value &change) {
    const llvm::json::Object *object = change.getAsObject();
    if (!object)
        return false;
    std::optional<llvm::StringRef> inserted = object->getString("text");
    if (!inserted)
        return false;
    if (!object->get("range")) {
        text = inserted->str();
        return true;
    }
    const llvm::json::Object *range = object->getObject("range");
    if (!range)
        return false;
    std::optional<Position> start = readPosition(range->getObject("start"));
    std::optional<Position> end = readPosition(range->getObject("end"));
    if (!start || !end)
        return false;
    LineIndex lines(text);
    size_t from = lines.offsetAt(*start);
    size_t to = lines.offsetAt(*end);
    if (to < from)
        return false;
    text.replace(from, to - from, inserted->data(), inserted->size());
    return true;
}

Document &DocumentStore::open(const std::string &uri, std::string text, int64_t version) {
    Document &document = documents_[uri];
    document.uri = uri;
    // an unsaved buffer has no path: it gets one that no import can name
    std::optional<std::string> path = pathFromUri(uri);
    document.path = path ? *path : "/saqut-untitled/" + std::to_string(documents_.size()) + ".sqt";
    document.key = canonicalPath(document.path);
    document.text = std::move(text);
    document.version = version;
    document.dirty = true;
    return document;
}

Document *DocumentStore::find(const std::string &uri) {
    auto found = documents_.find(uri);
    return found == documents_.end() ? nullptr : &found->second;
}

Document *DocumentStore::findByKey(const std::string &key) {
    for (auto &[uri, document] : documents_)
        if (document.key == key)
            return &document;
    return nullptr;
}

void DocumentStore::markDependents(const std::string &key) {
    for (auto &[uri, document] : documents_)
        if (document.dependencies.count(key))
            document.dirty = true;
}

void DocumentStore::markAll() {
    for (auto &[uri, document] : documents_)
        document.dirty = true;
}

} // namespace saqut::language
