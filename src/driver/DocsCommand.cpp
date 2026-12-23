// Prints the answer of `saqut docs` (driver/DocsCommand.h).
#include "driver/DocsCommand.h"

#include "docs/Answer.h"

#include <cstdio>
#include <cstdlib>
#include <unistd.h>

namespace saqut::driver {

int docsCommand(const char *word) {
    const char *noColor = std::getenv("NO_COLOR");
    bool color = isatty(STDOUT_FILENO) && !(noColor && *noColor);
    docs::Library library(docs::embeddedPages(), docs::embeddedIndex());
    docs::Answer answer = docs::answer(library, word, color);
    std::fputs(answer.error.c_str(), stderr);
    std::fputs(answer.out.c_str(), stdout);
    if (std::fflush(stdout) != 0 || std::ferror(stdout)) {
        std::fprintf(stderr, "saqut: cannot write to standard output\n");
        return 1;
    }
    return answer.code;
}

} // namespace saqut::driver
