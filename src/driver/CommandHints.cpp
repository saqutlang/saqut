// What to say to a command line that names no usable file or command (driver/CommandHints.h).
#include "driver/CommandHints.h"

#include "support/EditDistance.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <unistd.h>

namespace saqut::driver {

namespace {

constexpr std::string_view kCommands[] = {"run",  "build", "check", "ir",  "bench", "fmt", "exec",
                                          "docs", "lsp",   "dap",   "lab", "lint",  "help"};

// The command a mistyped word stands for, or empty: one edit, two in a word of five or more.
std::string_view similarCommand(std::string_view word) {
    std::string_view similar;
    size_t best = word.size() >= 5 ? 3 : 2;
    for (std::string_view command : kCommands) {
        size_t distance = editDistance(command, word);
        if (distance < best) {
            best = distance;
            similar = command;
        }
    }
    return similar;
}

} // namespace

bool isCommandName(std::string_view word) {
    for (std::string_view command : kCommands)
        if (command == word)
            return true;
    return false;
}

int reportUnknownCommand(const char *word, const char *usageLine) {
    std::error_code ignored;
    std::string source = std::string(word) + ".sqt";
    std::string_view similar = similarCommand(word);
    if (std::filesystem::is_regular_file(source, ignored))
        std::fprintf(stderr, "saqut: unknown command '%s'. To run the file: saqut %s\n", word,
                     source.c_str());
    else if (std::filesystem::is_regular_file(word, ignored))
        return reportUnusableFile(word);
    else if (std::string_view(word) == "version")
        std::fprintf(stderr, "saqut: unknown command 'version'. Did you mean `saqut --version`?\n");
    else if (!similar.empty())
        std::fprintf(stderr,
                     "saqut: unknown command '%s'. Did you mean `%.*s`? (saqut help lists the "
                     "commands)\n",
                     word, static_cast<int>(similar.size()), similar.data());
    else
        std::fprintf(stderr,
                     "saqut: unknown command '%s' (run, build, check, ir, bench, fmt, exec, docs, "
                     "lsp, dap, lab, lint, help; %s)\n",
                     word, usageLine);
    return 2;
}

int reportFolderForCheck(const char *folder) {
    std::error_code ignored;
    std::filesystem::path main = std::filesystem::path(folder) / "main.sqt";
    if (!std::filesystem::is_regular_file(main, ignored))
        main.replace_filename("<file>.sqt");
    std::fprintf(stderr,
                 "saqut: cannot open file '%s': it is a directory (check needs a file: saqut "
                 "check %s)\n",
                 folder, main.c_str());
    return 2;
}

int reportUnusableFile(const char *path) {
    if (::access(path, R_OK) != 0) {
        std::fprintf(stderr, "saqut: cannot open file '%s': %s\n", path, std::strerror(errno));
        return 2;
    }
    std::string renamed = std::filesystem::path(path).replace_extension(".sqt").string();
    std::fprintf(stderr, "saqut: '%s' is not a .sqt file (rename it to %s)\n", path,
                 renamed.c_str());
    return 2;
}

} // namespace saqut::driver
