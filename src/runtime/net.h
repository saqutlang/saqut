// The operations of the std module `net` over the runtime's table of connections and listeners
// (docs/research/native-libraries.md §1-§3). They know no saQut objects: ffi_net.cpp copies the
// arguments in and builds the results. An id is a number of the table that is never used twice,
// never the descriptor. A failure leaves its text in `why`; none of them panics.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace saqut::rt {

// The id of the new listener, -1 on failure. `address` is numeric.
int64_t netListen(const std::string &address, int port, std::string &why);
// The id of the next connection; 0 once the listener is closed; -1 on failure.
int64_t netAccept(int64_t listener, std::string &why);
// The id of the new connection, -1 on failure. `timeout` bounds the lookup and all attempts.
int64_t netConnect(const std::string &host, int port, int timeout, std::string &why);
// At least one and at most `max` bytes; nothing: the peer has finished.
bool netRead(int64_t connection, int64_t max, std::string &into, std::string &why);
// All of `data`, or a failure after which the connection is closed.
bool netWrite(int64_t connection, const std::string &data, std::string &why);
// Ends the outgoing direction (the peer reads the end); reading goes on. For std modules only.
bool netFinishWriting(int64_t connection, std::string &why);
void netSetTimeout(int64_t connection, int milliseconds);
void netCloseConnection(int64_t connection);
void netCloseListener(int64_t listener);

// The numeric addresses of `host`; false with `why`.
bool netLookup(const std::string &host, std::vector<std::string> &addresses, std::string &why);
// Empty when there is no such connection.
std::string netLocalAddress(int64_t connection);

// Empty / 0 when there is no such record.
// True: an open connection with nothing to read: not closed by the peer, no stray bytes.
bool netIsQuiet(int64_t connection);
int netLocalPort(int64_t listener);
std::string netRemoteAddress(int64_t connection);
int netRemotePort(int64_t connection);

// What is open now; for `--debug` and the tests.
int64_t netOpenCount();
// With debug checking: one line on stderr when something was left open.
void netReportUnclosed();

} // namespace saqut::rt
