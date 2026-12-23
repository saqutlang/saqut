// Reading the frontmatter of the pages and the section index (docs/Pages.h).
#include "docs/Pages.h"

namespace saqut::docs {

namespace {

std::string_view nextLine(std::string_view &rest) {
    size_t end = rest.find('\n');
    std::string_view line = rest.substr(0, end);
    rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
    return line;
}

std::string unquoted(std::string_view value) {
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
        value = value.substr(1, value.size() - 2);
    return std::string(value);
}

Page readPage(const PageSource &source) {
    Page page;
    page.name = source.name;
    std::string_view rest = source.text;
    if (rest.starts_with("---\n")) {
        nextLine(rest);
        while (!rest.empty()) {
            std::string_view line = nextLine(rest);
            if (line == "---")
                break;
            if (line.starts_with("title: "))
                page.title = unquoted(line.substr(7));
            else if (line.starts_with("description: "))
                page.description = unquoted(line.substr(13));
        }
    }
    page.body = rest;
    return page;
}

} // namespace

Library::Library(const std::vector<PageSource> &sources, std::string_view index) {
    for (const PageSource &source : sources)
        allPages.push_back(readPage(source));
    while (!index.empty()) {
        std::string_view line = nextLine(index);
        if (line.starts_with("= ")) {
            allSections.push_back({std::string(line.substr(2)), {}});
            continue;
        }
        for (const Page &page : allPages)
            if (page.name == line && !allSections.empty())
                allSections.back().pages.push_back(&page);
    }
}

} // namespace saqut::docs
