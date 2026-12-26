// Page and member lookup and the close names (docs/Search.h).
#include "docs/Search.h"

#include "docs/Signatures.h"
#include "support/CompilerMutation.h"
#include "support/EditDistance.h"

#include <algorithm>
#include <cctype>
#include <set>

namespace saqut::docs {

namespace {

std::string lower(std::string_view text) {
    std::string out(text);
    if (compilerMutation() != 487) // mutation 487: case counts
        for (char &c : out)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool hasWord(std::string_view text, const std::string &word) {
    std::string run;
    for (char c : lower(text) + " ") {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            run += c;
        } else {
            if (run == word)
                return true;
            run.clear();
        }
    }
    return false;
}

// `struct` is the page `structs`, `class` is `classes`.
bool hasWordOrPlural(std::string_view text, const std::string &word) {
    // mutation 492: only the word itself
    bool plural = compilerMutation() != 492;
    return hasWord(text, word) ||
           (plural && (hasWord(text, word + "s") || hasWord(text, word + "es")));
}

// How often the page writes `word` between backquotes.
long timesAsCode(std::string_view markdown, const std::string &word) {
    std::string text = lower(markdown), quoted = "`" + word + "`";
    long count = 0;
    for (size_t at = text.find(quoted); at != std::string::npos; at = text.find(quoted, at + 1))
        ++count;
    return count;
}

// `fs` of `fs.readFile`: the page name, `array` of `array-members`, or a word of its title.
bool pageIsCalled(const Page &page, const std::string &qualifier) {
    std::string name = lower(page.name);
    return name == qualifier || name == qualifier + "-members" || name == qualifier + "-module" ||
           hasWord(page.title, qualifier);
}

// The pages under the reference section, in sidebar order.
std::vector<const Page *> referencePages(const Library &library) {
    for (const Section &section : library.sections())
        if (section.title == kReferenceSection)
            return section.pages;
    return {};
}

// `HttpServer.accept` is called by that and by `accept`.
bool isCalled(const std::string &declared, const std::string &name) {
    std::string full = lower(declared);
    return full == name || full.substr(full.rfind('.') + 1) == name;
}

// The part without the entries that follow, when the list that names `name` stands before them.
std::string_view listedIn(std::string_view markdown, const std::vector<Entry> &entries,
                          const std::string &name) {
    if (entries.empty())
        return markdown;
    std::string_view before = markdown.substr(0, markdown.find(entries[0].markdown));
    std::vector<std::string> names = signatureNames(before);
    return std::find(names.begin(), names.end(), name) == names.end() ? markdown : before;
}

std::vector<Place> membersNamed(const Library &library, const std::string &name) {
    std::vector<Place> places;
    for (const Page *page : referencePages(library)) {
        size_t before = places.size();
        for (const Entry &entry : signatureEntries(page->body)) {
            if (!isCalled(entry.name, name))
                continue;
            bool dotted = entry.name.find('.') != std::string::npos;
            places.push_back({page,
                              {entry.heading, entry.markdown},
                              dotted ? entry.name.substr(entry.name.rfind('.') + 1) : entry.name,
                              dotted ? entry.name : page->name + "." + entry.name});
        }
        // the entry is the description: a table of a guide further down is not another place
        if (places.size() != before)
            continue;
        for (const Part &part : parts(*page)) {
            std::vector<Entry> entries = signatureEntries(part.markdown);
            std::vector<std::string> listed = signatureNames(part.markdown);
            // the entries' own names come first and are already placed
            for (size_t i = entries.size(); i < listed.size(); ++i)
                if (lower(listed[i]) == name) {
                    Part shown = {part.heading, listedIn(part.markdown, entries, listed[i])};
                    places.push_back({page, shown, listed[i], page->name + "." + listed[i]});
                    break;
                }
        }
    }
    return places;
}

// `HttpFetch` and `httpFetch` are two names: the case decides when it can.
std::vector<Place> preferCase(std::vector<Place> places, std::string_view word) {
    auto last = [](std::string_view name) { return name.substr(name.rfind('.') + 1); };
    auto exact = [&](const Place &place) { return last(place.name) == last(word); };
    if (std::any_of(places.begin(), places.end(), exact))
        std::erase_if(places, [&](const Place &place) { return !exact(place); });
    return places;
}

// A qualifier that is a heading word (`stderr.write`) picks that part, else it picks pages.
std::vector<Place> narrowed(const std::vector<Place> &places, const std::string &qualifier) {
    std::vector<Place> byHeading, byPage;
    for (const Place &place : places) {
        if (hasWord(place.part.heading, qualifier))
            byHeading.push_back(place);
        if (pageIsCalled(*place.page, qualifier))
            byPage.push_back(place);
    }
    return byHeading.empty() ? byPage : byHeading;
}

} // namespace

std::vector<Part> parts(const Page &page) {
    std::vector<Part> found;
    std::string_view body = page.body;
    size_t start = 0;
    std::string title;
    bool inCode = false;
    for (size_t at = 0; at < body.size();) {
        size_t end = body.find('\n', at);
        size_t next = end == std::string_view::npos ? body.size() : end + 1;
        std::string_view line = body.substr(at, next - at);
        if (line.starts_with("```"))
            inCode = !inCode;
        if (!inCode && line.starts_with("## ")) {
            found.push_back({title, body.substr(start, at - start)});
            title = line.substr(3, line.find_last_not_of('\n') - 2);
            start = at;
        }
        at = next;
    }
    found.push_back({title, body.substr(start)});
    return found;
}

const Page *findPage(const Library &library, std::string_view word) {
    std::string wanted = lower(word);
    for (const Page &page : library.pages())
        if (lower(page.name) == wanted)
            return &page;
    for (const Page &page : library.pages())
        if (lower(page.title) == wanted)
            return &page;
    return nullptr;
}

const Page *findPluralPage(const Library &library, std::string_view word) {
    std::string wanted = lower(word);
    if (compilerMutation() == 1174) // mutation 1174: a member comes before the plural page
        return nullptr;
    for (const Page &page : library.pages())
        if (lower(page.name) == wanted + "s" || lower(page.name) == wanted + "es")
            return &page;
    return nullptr;
}

std::vector<Place> findMember(const Library &library, std::string_view word) {
    std::string wanted = lower(word);
    size_t dot = wanted.rfind('.');
    if (dot == std::string::npos)
        return preferCase(membersNamed(library, wanted), word);
    std::vector<Place> whole = membersNamed(library, wanted); // `HttpServer.accept`
    if (!whole.empty())
        return preferCase(whole, word);
    std::vector<Place> places = preferCase(membersNamed(library, wanted.substr(dot + 1)), word);
    if (compilerMutation() == 488) // mutation 488: the qualifier is ignored
        return places;
    return narrowed(places, wanted.substr(0, dot));
}

std::vector<const Page *> pagesAbout(const Library &library, std::string_view word) {
    std::string wanted = lower(word);
    // `.` only separates a page from a name; `??` and other operators are asked about.
    // mutation 495: a dot names pages
    if (wanted.empty() || (wanted == "." && compilerMutation() != 495))
        return {};
    std::vector<const Page *> named, byHeading;
    std::vector<std::pair<long, const Page *>> byCode;
    for (const Page &page : library.pages()) {
        std::vector<Part> all = parts(page);
        if (hasWordOrPlural(page.name, wanted) || hasWordOrPlural(page.title, wanted))
            named.push_back(&page);
        else if (std::any_of(all.begin(), all.end(), [&](const Part &part) {
                     return hasWordOrPlural(part.heading, wanted);
                 }))
            byHeading.push_back(&page);
        if (long count = timesAsCode(page.body, wanted))
            byCode.emplace_back(-count, &page);
    }
    // `struct` is what the page `structs` is about, not one of its places
    for (const Page *page : named)
        if (compilerMutation() != 492 &&
            (lower(page->name) == wanted + "s" || lower(page->name) == wanted + "es"))
            return {page};
    if (!named.empty()) { // the title says it; the headings are further reading
        named.insert(named.end(), byHeading.begin(), byHeading.end());
        return named;
    }
    std::stable_sort(byCode.begin(), byCode.end(),
                     [](const auto &a, const auto &b) { return a.first < b.first; });
    for (const auto &[count, page] : byCode)
        if (named.size() < 5)
            named.push_back(page);
    for (const Page *page : byHeading)
        if (named.size() < 5 && std::find(named.begin(), named.end(), page) == named.end())
            named.push_back(page);
    return named;
}

std::vector<std::string> similarNames(const Library &library, std::string_view word) {
    std::string wanted = lower(word.substr(word.rfind('.') + 1));
    if (wanted.empty())
        return {};
    std::set<std::string> candidates;
    for (const Page &page : library.pages())
        candidates.insert(page.name);
    for (const Page *page : referencePages(library))
        for (const std::string &name : signatureNames(page->body))
            candidates.insert(name.substr(name.rfind('.') + 1));
    // closest first: a short word allows one edit only, or anything would be "similar"
    std::vector<std::pair<size_t, std::string>> close;
    for (const std::string &name : candidates) {
        size_t distance = editDistance(lower(name), wanted);
        bool contains = wanted.size() >= 3 && lower(name).find(wanted) != std::string::npos;
        if (distance <= (wanted.size() <= 3 ? 1u : 2u) || contains)
            close.emplace_back(distance, name);
    }
    std::sort(close.begin(), close.end());
    std::vector<std::string> names;
    for (size_t i = 0; i < close.size() && i < 5; ++i)
        names.push_back(close[i].second);
    return names;
}

} // namespace saqut::docs
