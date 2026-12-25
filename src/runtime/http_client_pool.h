// Idle client connections by `host:port`, at most 8 of each, closed after 60 s without use.
#pragma once

#include <cstdint>
#include <string>

namespace saqut::rt {

// A kept connection the peer has not closed, or 0.
int64_t httpPoolTake(const std::string &key);
void httpPoolPut(const std::string &key, int64_t connection);
void httpPoolClear();

} // namespace saqut::rt
