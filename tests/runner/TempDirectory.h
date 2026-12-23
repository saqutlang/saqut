// The directory of a `// TEMP_DIR` test program. Under a new directory of its own:
//   work/     the program runs here; holds `loop` (a link to itself), `up/back` (a link to `..`),
//             `out` (a link to ../outside), `fifo`, `sealed` (a file) and `closed/` (a directory)
//             without any permission, and `tree/out` (a link to the same `outside`)
//   outside/  `keep.txt`: what a link points to and must survive
// Everything is removed again; nothing outside is touched.
#pragma once

#include <filesystem>
#include <string>

class TempDirectory {
  public:
    TempDirectory();
    ~TempDirectory();
    TempDirectory(const TempDirectory &) = delete;
    TempDirectory &operator=(const TempDirectory &) = delete;
    std::string work() const { return (base_ / "work").string(); }

  private:
    std::filesystem::path base_;
};
