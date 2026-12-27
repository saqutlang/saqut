// What `saqut lab` finds in the program without running it (DECISIONS.md K-179): functions that
// nothing calls, and the largest files and functions of the user. Read from the checked program.
#pragma once

#include <string>

namespace saqut::compiler {
class CheckedProgram;
}

namespace saqut::lab {

// The sections of the report, each with a heading; a list with nothing in it is left out.
std::string findingsText(const compiler::CheckedProgram &checked);

} // namespace saqut::lab
