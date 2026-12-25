// The names the signatures of a reference page declare. Two forms: an entry, a `###` or `####`
// heading over a ```saqut signature``` block (`#### HttpServer.accept`), and the code that starts a
// list item or the first cell of a table row (`- `int pid()``, `| `first()`, `last()` | ... |`).
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace saqut::docs {

struct Entry {
    std::string name;          // the first word of the heading
    std::string heading;       // the whole heading
    std::string_view markdown; // the heading up to the next one of its level or above
};

std::vector<Entry> signatureEntries(std::string_view markdown);

// Both forms; what stands inside an entry declares nothing more.
std::vector<std::string> signatureNames(std::string_view markdown);

} // namespace saqut::docs
