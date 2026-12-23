// `saqut docs [topic|name]`: the documentation embedded in the binary.
#pragma once

namespace saqut::driver {

// `word` is null for the topic list. The exit code of the process.
int docsCommand(const char *word);

} // namespace saqut::driver
