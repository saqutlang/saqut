// Lays the items out in lines: where a line breaks (Layout.cpp) and where it starts
// (Indenter.cpp). LineSplitter.cpp asks for more breaks until no line is over 100 characters.
#pragma once

#include "format/Items.h"

#include <string>
#include <vector>

namespace saqut::format {

constexpr size_t kIndentWidth = 4;
constexpr size_t kLineLimit = 100;

// The breaks the splitter asks for, on top of the structural and the written ones.
struct Requests {
    std::vector<bool> breakBefore; // by item
    std::vector<bool> expanded;    // by block `{`: does not keep its one line
    std::vector<bool> refilled;    // by item: the written break in front of it does not count

    explicit Requests(size_t items) : breakBefore(items), expanded(items), refilled(items) {}
};

struct Placed {
    bool breakBefore = false;
    bool blankBefore = false;
    size_t spaces = 0; // in front of the item: the indentation when `breakBefore`
    size_t column = 0; // where the item starts, in characters
    size_t end = 0;    // where it ends
    size_t lineIndent = 0;
    bool inInline = false; // inside a one-line block: no break here
};

std::vector<Placed> layOut(const std::vector<Item> &items, const Requests &requests);
// Which block `{` keep their one line.
std::vector<bool> inlineBlocks(const std::vector<Item> &items, const Requests &requests);
// Adds breaks for the lines over the limit; false when there is nothing left to do.
bool splitLongLines(const std::vector<Item> &items, const std::vector<Placed> &placed,
                    Requests &requests);

} // namespace saqut::format
