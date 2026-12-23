// The whole answer of `saqut docs [word]`, as text and exit code.
#pragma once

#include "docs/Pages.h"

#include <string>

namespace saqut::docs {

struct Answer {
    std::string out;
    std::string error;
    int code = 0;
};

// Without a word the list of topics; `color` allows bold headings.
Answer answer(const Library &library, const char *word, bool color);

} // namespace saqut::docs
