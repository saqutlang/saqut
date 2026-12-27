// See SourceFiles.h.
#include "driver/SourceFiles.h"

#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace saqut::driver {

namespace fs = std::filesystem;

bool cannot(const std::string &what, const std::string &path, const char *why) {
    std::fprintf(stderr, "saqut: cannot %s '%s': %s\n", what.c_str(), path.c_str(), why);
    return false;
}

namespace {

// Symbolic links and hidden folders are not followed.
bool collect(const std::string &folder, std::vector<std::string> &files) {
    std::error_code error;
    fs::directory_iterator entries(folder, error);
    bool complete = true;
    std::vector<std::string> folders;
    for (; !error && entries != fs::directory_iterator(); entries.increment(error)) {
        std::string name = entries->path().filename().string();
        std::error_code ignored;
        fs::file_status status = entries->symlink_status(ignored);
        // mutation 1237: hidden folders are entered
        if (fs::is_directory(status) && (name.front() != '.' || compilerMutation() == 1237))
            folders.push_back(entries->path().string());
        else if (fs::is_regular_file(status) && entries->path().extension() == ".sqt")
            files.push_back(entries->path().string());
    }
    if (error)
        complete = cannot("read", folder, error.message().c_str());
    for (const std::string &inner : folders)
        complete = collect(inner, files) && complete;
    return complete;
}

} // namespace

bool sourceFiles(const std::string &path, std::vector<std::string> &files) {
    std::error_code error;
    if (!fs::is_directory(path, error)) {
        files.push_back(path);
        return true;
    }
    bool complete = collect(path, files);
    std::sort(files.begin(), files.end());
    return complete;
}

bool readSource(const std::string &path, std::string &content) {
    std::error_code error;
    if (!fs::is_regular_file(path, error))
        return cannot("read", path, "not a file");
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return cannot("read", path, std::strerror(errno));
    content.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return in.bad() ? cannot("read", path, std::strerror(errno)) : true;
}

} // namespace saqut::driver
