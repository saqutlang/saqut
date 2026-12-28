// Shared parts of the test runners (driver/TestRunner.h).
#include "runner/TestRunner.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace saqut::driver {

namespace {

std::string takeAll(std::FILE *file) {
    std::string text;
    std::fseek(file, 0, SEEK_SET);
    char chunk[4096];
    size_t count;
    while ((count = std::fread(chunk, 1, sizeof chunk, file)) > 0)
        text.append(chunk, count);
    std::fclose(file);
    return text;
}

} // namespace

ProcessResult runInChild(const std::function<int()> &program) {
    std::FILE *outFile = std::tmpfile(), *errFile = std::tmpfile();
    std::fflush(stdout);
    std::fflush(stderr);
    pid_t child = fork();
    if (child == 0) {
        dup2(fileno(outFile), 1);
        dup2(fileno(errFile), 2);
        int code = program();
        std::fflush(stdout);
        std::fflush(stderr);
        _exit(code);
    }
    int status = 0;
    struct rusage usage{};
    wait4(child, &status, 0, &usage);
    ProcessResult result;
    result.code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    result.out = takeAll(outFile);
    result.err = takeAll(errFile);
    result.peakRssMb = usage.ru_maxrss / 1024;
    return result;
}

std::vector<std::string> splitLines(const std::string &text) {
    std::vector<std::string> lines;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line))
        lines.push_back(line);
    return lines;
}

std::vector<std::filesystem::path> listFiles(const std::filesystem::path &directory,
                                             const char *extension) {
    std::vector<std::filesystem::path> files;
    if (std::filesystem::exists(directory))
        for (auto &entry : std::filesystem::directory_iterator(directory))
            if (entry.path().extension() == extension)
                files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    return files;
}

bool takeDirective(const std::string &line, const char *tag, std::string &value) {
    size_t length = std::strlen(tag);
    if (line.compare(0, length, tag) != 0)
        return false;
    value = line.substr(length);
    return true;
}

namespace {

// upper case without `_`, `-` and spaces
std::string plainName(const std::string &name) {
    std::string plain;
    for (char c : name)
        if (c != '_' && c != '-' && c != ' ')
            plain += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return plain;
}

// at most one character added, removed or changed
bool almostSame(const std::string &a, const std::string &b) {
    if (a.size() > b.size())
        return almostSame(b, a);
    if (b.size() - a.size() > 1)
        return false;
    size_t i = 0;
    while (i < a.size() && a[i] == b[i])
        ++i;
    return a.substr(i + (a.size() == b.size() && i < a.size())) == b.substr(std::min(i + 1, b.size()));
}

} // namespace

bool looksLikeDirective(const std::string &line, const char *marker,
                        const std::vector<std::string> &names) {
    size_t at = line.find_first_not_of(" \t");
    if (at == std::string::npos || line.compare(at, std::strlen(marker), marker) != 0)
        return false;
    at = line.find_first_not_of(std::string(" \t") + marker, at);
    if (at == std::string::npos)
        return false;
    // `name:` in any case, or a run of capitals
    size_t end = at;
    while (end < line.size() && (std::isalpha(static_cast<unsigned char>(line[end])) ||
                                 line[end] == '_' || line[end] == '-'))
        ++end;
    bool colon = end > at && end < line.size() && line[end] == ':';
    if (!colon) {
        end = at;
        while (end < line.size() && (std::isupper(static_cast<unsigned char>(line[end])) ||
                                     line[end] == '_' || line[end] == '-' || line[end] == ' '))
            ++end;
    }
    std::string word = line.substr(at, end - at), plain = plainName(word);
    for (const std::string &name : names)
        if (almostSame(plain, plainName(name)) || (colon && word.rfind(name + "_", 0) == 0))
            return true;
    return false;
}

void TestReport::check(bool ok, const std::string &what, const std::string &detail) {
    ++checks;
    if (ok)
        return;
    ++failures;
    std::printf("  [FAIL] %s%s\n         %s\n", prefix, what.c_str(), detail.c_str());
}

} // namespace saqut::driver
