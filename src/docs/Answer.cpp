// The topic list, a page, the places of a member, or the close names (docs/Answer.h).
#include "docs/Answer.h"

#include "docs/Search.h"
#include "docs/TerminalPage.h"
#include "docs/TextLayout.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::docs {

namespace {

// Longer than this, several places are only listed.
constexpr long kLongestAnswer = 120;

std::string topicList(const Library &library, bool color) {
    size_t widest = 0;
    for (const Page &page : library.pages())
        widest = std::max(widest, columns(page.name));
    std::string out;
    for (const Section &section : library.sections()) {
        out += heading(section.title, '-', color);
        for (const Page *page : section.pages) {
            std::string prefix = "  " + page->name;
            prefix += std::string(widest - columns(page->name) + 2, ' ');
            for (const std::string &line :
                 wrap(plainText(page->description), kTerminalWidth - columns(prefix))) {
                out += prefix + line + "\n";
                prefix.assign(widest + 4, ' ');
            }
        }
        out += "\n";
    }
    return out + "saqut docs <topic>   read a page\n"
                 "saqut docs <name>    find a function or member (readFile, fs.readFile)\n";
}

std::string pageText(const Page &page, bool color) {
    std::string out = heading(page.title, '=', color);
    for (const std::string &line : wrap(plainText(page.description), kTerminalWidth))
        out += line + "\n";
    return out + "\n" + renderMarkdown(page.body, color);
}

std::string where(const Place &place) {
    return place.part.heading.empty() ? place.page->name
                                      : place.page->name + ", \"" + place.part.heading + "\"";
}

std::string partText(const Place &place, bool color) {
    return "Page: " + place.page->name + " (" + place.page->title + ")\n\n" +
           renderMarkdown(place.part.markdown, color);
}

// Every place with its section, or only how to choose one when that is too much to read.
std::string memberText(const std::vector<Place> &places, bool qualified, bool color) {
    if (places.size() == 1)
        return partText(places[0], color);
    std::string name = places[0].name;
    std::string out = "`" + name + "` is in " + std::to_string(places.size()) + " places:\n";
    for (const Place &place : places)
        out += "  " + where(place) + ": saqut docs " + place.command + "\n";
    std::string sections;
    for (const Place &place : places)
        sections += "\n" + partText(place, color);
    bool tooLong = std::count(sections.begin(), sections.end(), '\n') > kLongestAnswer;
    if (tooLong && !qualified && compilerMutation() != 489) // mutation 489: everything is printed
        return out + "\nChoose one, for example: saqut docs " + places[0].command + "\n";
    return out + sections;
}

// One page is shown, several are listed.
std::string aboutText(const std::vector<const Page *> &pages, std::string_view word, bool color) {
    if (pages.size() == 1)
        return pageText(*pages[0], color);
    std::string out = "Pages about `" + std::string(word) + "`:\n";
    size_t widest = 0;
    for (const Page *page : pages)
        widest = std::max(widest, columns(page->name));
    for (const Page *page : pages)
        out += "  saqut docs " + page->name + std::string(widest - columns(page->name) + 2, ' ') +
               page->title + "\n";
    return out;
}

Answer notFound(const Library &library, std::string_view word) {
    Answer result;
    result.error = "saqut: no topic or function named '" + std::string(word) + "'";
    const char *separator = "; similar names: ";
    for (const std::string &name : similarNames(library, word)) {
        result.error += separator + name;
        separator = ", ";
    }
    result.error += " (saqut docs lists the topics)\n";
    result.code = 1;
    return result;
}

} // namespace

Answer answer(const Library &library, const char *word, bool color) {
    if (!word)
        return {topicList(library, color), "", 0};
    std::vector<Place> places = findMember(library, word);
    const Page *found = findPage(library, word);
    if (const Page *page = found ? found : findPluralPage(library, word)) {
        std::string out = pageText(*page, color);
        if (!places.empty() && compilerMutation() != 480) { // mutation 480: the function is unsaid
            out += "\nThere is also a function `" + places[0].name + "`:\n";
            for (const Place &place : places)
                out += "  " + where(place) + ": saqut docs " + place.command + "\n";
        }
        return {out, "", 0};
    }
    if (places.empty()) {
        std::vector<const Page *> pages = pagesAbout(library, word);
        return pages.empty() ? notFound(library, word)
                             : Answer{aboutText(pages, word, color), "", 0};
    }
    bool qualified = std::string_view(word).find('.') != std::string_view::npos;
    return {memberText(places, qualified, color), "", 0};
}

} // namespace saqut::docs
