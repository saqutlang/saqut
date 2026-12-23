// TempDirectory: see TempDirectory.h.
#include "TempDirectory.h"

#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <sys/stat.h>

namespace fs = std::filesystem;

TempDirectory::TempDirectory() {
    std::string pattern = (fs::temp_directory_path() / "saqut-test-XXXXXX").string();
    if (mkdtemp(pattern.data()) == nullptr)
        throw std::runtime_error("cannot make a temporary directory");
    base_ = pattern;
    fs::create_directories(base_ / "work" / "up");
    fs::create_directories(base_ / "work" / "closed");
    fs::create_directory(base_ / "work" / "tree");
    fs::create_directory(base_ / "outside");
    std::ofstream(base_ / "outside" / "keep.txt") << "kept";
    std::ofstream(base_ / "work" / "sealed") << "sealed";
    fs::create_symlink("loop", base_ / "work" / "loop");
    fs::create_directory_symlink("..", base_ / "work" / "up" / "back");
    fs::create_directory_symlink("../outside", base_ / "work" / "out");
    fs::create_directory_symlink("../../outside", base_ / "work" / "tree" / "out");
    if (mkfifo((base_ / "work" / "fifo").c_str(), 0600) != 0)
        throw std::runtime_error("cannot make a FIFO");
    chmod((base_ / "work" / "sealed").c_str(), 0);
    chmod((base_ / "work" / "closed").c_str(), 0);
}

TempDirectory::~TempDirectory() {
    chmod((base_ / "work" / "closed").c_str(), 0700); // to be removable
    std::error_code error;
    fs::remove_all(base_, error);
}
