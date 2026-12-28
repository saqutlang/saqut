// The file `build` produces: it appears whole or not at all, and never over a source file.
#pragma once

#include <string>
#include <vector>

namespace saqut::driver {

// False after reporting why `path` cannot receive the output; `sources` are the files of the
// program. A `.sqt` name is refused too unless the caller has not loaded the program's files yet: a
// source among them gets the more telling message.
bool checkOutputPath(const std::string &path, const std::vector<std::string> &sources,
                     bool refuseSourceName = true);

// A private directory next to the output, removed with everything left in it. Being on the same
// file system, a file made here can be renamed over the output in one step.
class BuildDirectory {
  public:
    BuildDirectory() = default;
    BuildDirectory(const BuildDirectory &) = delete;
    ~BuildDirectory();

    // False after reporting that nothing can be written next to `output`.
    bool create(const std::string &output);
    std::string file(const char *name) const { return path_ + "/" + name; }

  private:
    std::string path_;
};

} // namespace saqut::driver
