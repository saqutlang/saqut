// What `saqut docs <word>` means: a page, or a function or member named in the reference pages.
#pragma once

#include "docs/Pages.h"

#include <string>
#include <string_view>
#include <vector>

namespace saqut::docs {

// The sidebar section whose pages list signatures.
inline constexpr std::string_view kReferenceSection = "Standard Library";

// A part of a page: the lead (empty `heading`) or what a `##` heading starts.
struct Part {
    std::string heading;
    std::string_view markdown; // with the `##` line
};

std::vector<Part> parts(const Page &page);

// By page name, then by title; ASCII case does not count. Null when there is none.
const Page *findPage(const Library &library, std::string_view word);

struct Place {
    const Page *page;
    Part part;
    std::string name;    // as the page writes it
    std::string command; // what `saqut docs` takes to show this place alone
};

// The page whose name is the plural of `word` (`error` -> `errors`): it is what the word asks
// about, also when a member has the same name. Null when there is none.
const Page *findPluralPage(const Library &library, std::string_view word);

// Where a signature names `word` (`readFile`, `fs.readFile` or `HttpServer.accept`): one place per
// entry, and one per part of a page for the names listed outside entries.
std::vector<Place> findMember(const Library &library, std::string_view word);

// The pages about a word that names neither a page nor a member (`struct`, `mutex`): by title, else
// five at most: those that write it as code most often, then those with it in a heading.
std::vector<const Page *> pagesAbout(const Library &library, std::string_view word);

// At most five page and member names close to `word`.
std::vector<std::string> similarNames(const Library &library, std::string_view word);

} // namespace saqut::docs
