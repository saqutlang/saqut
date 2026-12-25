// Channel sources that hold something open (a pipe of a child, a watched path), so that they can
// be listed as resources (resources.h): a source is stopped by number, under a lock that its
// destructor takes too.
#pragma once

#include "runtime/channel.h"

#include <cstdint>

namespace saqut::rt {

int64_t sourceAdd(ChannelSource *source); // the number; the source removes itself when it dies
void sourceRemove(int64_t id);            // first thing in that destructor
void sourceStop(int64_t id);              // closes the channel's end; nothing when it is gone

} // namespace saqut::rt
