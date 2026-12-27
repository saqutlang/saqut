// The files of `saqut fmt`: finding them, reading them and replacing them safely. A file that does
// not change is not touched.
#include "driver/FormatCommand.h"

#include "format/Formatter.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace saqut::driver {

namespace fs = std::filesystem;

namespace {

constexpr int kNotFormatted = 1;
constexpr int kFailed = 2;

bool cannot(const std::string &what, const std::string &path, const char *why) {
    std::fprintf(stderr, "saqut: cannot %s '%s': %s\n", what.c_str(), path.c_str(), why);
    return false;
}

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

bool readWhole(const std::string &path, std::string &content) {
    std::error_code error;
    if (!fs::is_regular_file(path, error))
        return cannot("read", path, "not a file");
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return cannot("read", path, std::strerror(errno));
    content.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return in.bad() ? cannot("read", path, std::strerror(errno)) : true;
}

bool writeAll(int descriptor, const std::string &content) {
    size_t done = 0;
    while (done < content.size()) {
        ssize_t written = ::write(descriptor, content.data() + done, content.size() - done);
        if (written < 0 && errno != EINTR)
            return false;
        done += written > 0 ? static_cast<size_t>(written) : 0;
    }
    return true;
}

// A new file next to the old one takes its place in one step; a symbolic link stays a link.
bool replace(const std::string &path, const std::string &content) {
    std::error_code error;
    std::string target = fs::canonical(path, error).string();
    struct stat old{};
    if (error || ::stat(target.c_str(), &old) != 0)
        return cannot("write", path, std::strerror(errno));
    // mutation 1238: a write protected file is replaced
    if (::access(target.c_str(), W_OK) != 0 && compilerMutation() != 1238)
        return cannot("write", path, std::strerror(errno));
    std::string temporary = target + ".fmt-XXXXXX";
    int descriptor = ::mkstemp(temporary.data());
    if (descriptor < 0)
        return cannot("write", path, std::strerror(errno));
    // the owner can only be kept by who may give files away
    if (::fchown(descriptor, old.st_uid, old.st_gid) != 0 && errno != EPERM)
        std::fprintf(stderr, "saqut: cannot keep the owner of '%s'\n", path.c_str());
    bool written = ::fchmod(descriptor, old.st_mode & 07777) == 0 &&
                   writeAll(descriptor, content) && ::fsync(descriptor) == 0;
    written = ::close(descriptor) == 0 && written;
    if (written && ::rename(temporary.c_str(), target.c_str()) == 0)
        return true;
    cannot("write", path, std::strerror(errno));
    ::unlink(temporary.c_str());
    return false;
}

int formatOne(const std::string &path, bool checkOnly) {
    std::string content;
    if (!readWhole(path, content))
        return kFailed;
    format::FormatResult result = format::formatSource(content, path);
    if (!result.ok) {
        std::fputs(result.error.c_str(), stderr);
        return kFailed;
    }
    if (result.text == content && compilerMutation() != 1239) // mutation 1239: always rewritten
        return 0;
    if (checkOnly) {
        std::printf("%s\n", path.c_str());
        return kNotFormatted;
    }
    return replace(path, result.text) ? 0 : kFailed;
}

} // namespace

int formatCommand(const std::string &path, bool checkOnly) {
    std::error_code error;
    std::vector<std::string> files;
    int code = 0;
    if (fs::is_directory(path, error)) {
        if (!collect(path, files))
            code = kFailed;
        std::sort(files.begin(), files.end());
    } else {
        files.push_back(path);
    }
    for (const std::string &file : files)
        code = std::max(code, formatOne(file, checkOnly));
    return code;
}

} // namespace saqut::driver
