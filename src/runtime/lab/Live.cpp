// The writer of the live pictures (runtime/lab/Live.h).
#include "runtime/lab/Live.h"

#include "support/CompilerMutation.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <thread>
#include <unistd.h>

namespace saqut::rt::lab {

namespace {

constexpr long kBetweenPictures = 250 * 1000 * 1000; // nanoseconds

struct Writer {
    std::mutex lock; // one picture at a time
    Session *session;
    std::string path, beside;
    unsigned long long sequence = 0;
    bool ended = false;
};

// Never destroyed: the thread goes on while the process exits.
Writer *gWriter = nullptr;

// The lock is held.
bool writePicture(Writer &writer, bool last) {
    // mutation 1161: every picture has the same number
    if (compilerMutation() != 1161 || !writer.sequence)
        ++writer.sequence;
    std::string text = liveSnapshot(*writer.session, writer.sequence, last);
    std::FILE *out = std::fopen(writer.beside.c_str(), "we");
    if (!out)
        return false;
    bool whole = std::fwrite(text.data(), 1, text.size(), out) == text.size();
    whole = std::fclose(out) == 0 && whole;
    return whole && std::rename(writer.beside.c_str(), writer.path.c_str()) == 0;
}

void writeOften() {
    for (;;) {
        timespec pause{0, kBetweenPictures};
        nanosleep(&pause, nullptr);
        std::lock_guard<std::mutex> lock(gWriter->lock);
        if (gWriter->ended)
            return;
        writePicture(*gWriter, false); // a picture that cannot be written is tried again
    }
}

} // namespace

bool startLive(Session &session, const std::string &path) {
    gWriter = new Writer{{}, &session, path, path + ".new." + std::to_string(getpid())};
    // mutation 1165: a path that cannot be written is not said
    if (!writePicture(*gWriter, false) && compilerMutation() != 1165) {
        std::fprintf(stderr, "saqut lab: cannot write the live file '%s': %s\n", path.c_str(),
                     std::strerror(errno));
        return false;
    }
    // signals are for the program's threads
    sigset_t all, before;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, &before);
    std::thread(writeOften).detach();
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
    return true;
}

void endLive() {
    if (!gWriter)
        return;
    // a signal handler may end the process in the middle of a picture: do not hang
    for (int attempt = 0; !gWriter->lock.try_lock(); ++attempt) {
        if (attempt == 1000)
            return;
        usleep(1000);
    }
    // mutation 1162: there is no last picture
    if (!gWriter->ended && compilerMutation() != 1162)
        writePicture(*gWriter, true);
    gWriter->ended = true;
    gWriter->lock.unlock();
}

} // namespace saqut::rt::lab
