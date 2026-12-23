// The documentation pages of `saqut docs`: the English pages of the site (docs/site), embedded in
// the binary as they are written, and their list by section.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace saqut::docs {

struct PageSource {
    const char *name; // the file name without `.md`
    const char *text;
};

// Generated (cmake/EmbedDocumentation.cmake) from docs/site.
const std::vector<PageSource> &embeddedPages();
// docs/site/index.txt: `= <section>` lines, each followed by its page names.
const char *embeddedIndex();

struct Page {
    std::string name;
    std::string title;
    std::string description;
    std::string body; // the Markdown after the frontmatter
};

struct Section {
    std::string title;
    std::vector<const Page *> pages;
};

// The pages and the sidebar over them. Not copyable: sections point into `pages`.
class Library {
  public:
    Library(const std::vector<PageSource> &sources, std::string_view index);
    Library(const Library &) = delete;
    Library &operator=(const Library &) = delete;

    const std::vector<Page> &pages() const { return allPages; }
    const std::vector<Section> &sections() const { return allSections; }

  private:
    std::vector<Page> allPages;
    std::vector<Section> allSections;
};

} // namespace saqut::docs
