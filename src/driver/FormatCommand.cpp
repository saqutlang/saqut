// `saqut fmt`: the files are formatted and replaced safely. A file that does not change is not
// touched. Finding and reading them is SourceFiles.cpp.
#include "driver/FormatCommand.h"

#include "driver/SourceFiles.h"
#include "format/Formatter.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace saqut::driver {

namespace fs = std::filesystem;

namespace {

constexpr int kNotFormatted = 1;
constexpr int kFailed = 2;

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
    if (!readSource(path, content))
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
    std::vector<std::string> files;
    int code = sourceFiles(path, files) ? 0 : kFailed;
    for (const std::string &file : files)
        code = std::max(code, formatOne(file, checkOnly));
    return code;
}

} // namespace saqut::driver
