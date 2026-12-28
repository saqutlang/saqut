// The Debug Adapter Protocol side of the debugger (DECISIONS.md K-136): requests become calls of
// `Debugger`, its Listener calls become events. It knows nothing about how the engine works.
//
// One thread handles requests (handle) and sends events (deliverEvents). The Listener functions
// only queue, so an event never overtakes the response of the request that caused it.
#pragma once

#include "debugger/Debugger.h"

#include <llvm/Support/JSON.h>

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace saqut::debugger {

class DebugAdapter : public Listener {
  public:
    using Send = std::function<void(llvm::json::Value)>;
    using Factory = std::function<std::unique_ptr<Debugger>(Listener &)>;

    // `wake` is called (on any thread) when events are waiting for deliverEvents.
    DebugAdapter(Send send, Factory factory, std::function<void()> wake = {})
        : send_(std::move(send)), factory_(std::move(factory)), wake_(std::move(wake)) {}

    void handle(const llvm::json::Value &message);
    void deliverEvents();
    bool hasEvents();
    bool finished() const { return finished_; } // after `disconnect`

    void stopped(const Stop &stop) override;
    void output(const std::string &text, bool isError) override;
    void exited(int code) override;

  private:
    struct Event {
        enum class Kind { Stopped, Output, Exited } kind;
        Stop stop;
        std::string text;
        bool isError = false;
        int code = 0;
    };
    // What a `variablesReference` of the client stands for, until the program continues.
    struct Reference {
        enum class Kind { Locals, Memory, Children } kind;
        uint64_t id = 0;    // Locals: the frame; Children: the engine's reference
        bool array = false; // Children: elements
        std::string path;   // the expression of the value, for `evaluateName`
    };
    struct Reply {
        llvm::json::Object body = llvm::json::Object();
        std::string error;          // not empty: the request failed
        std::function<void()> then; // runs after the response is sent
        bool showUser = true;       // false: the editor shows no box for this failure
    };
    static Reply success(llvm::json::Object body = llvm::json::Object()) {
        return Reply{std::move(body), std::string(), nullptr};
    }
    static Reply failure(std::string error) {
        return Reply{llvm::json::Object(), std::move(error), nullptr};
    }

    void queue(Event event);
    void sendEvent(llvm::StringRef name, llvm::json::Object body);
    Reply dispatch(llvm::StringRef command, const llvm::json::Object &arguments);

    Reply initialize(const llvm::json::Object &arguments);
    Reply launch(const llvm::json::Object &arguments);
    Reply setBreakpoints(const llvm::json::Object &arguments);
    Reply configurationDone();
    Reply resume(llvm::StringRef command, const llvm::json::Object &arguments);
    Reply disconnect();

    // Looking at the program (DebugAdapterInspect.cpp)
    Reply threads();
    Reply stackTrace(const llvm::json::Object &arguments);
    Reply scopes(const llvm::json::Object &arguments);
    Reply variables(const llvm::json::Object &arguments);
    Reply evaluate(const llvm::json::Object &arguments);
    Reply evaluateExpression(const llvm::json::Object &arguments);
    Reply exceptionInfo();
    llvm::json::Object variableObject(const Variable &variable, const std::string &path);
    llvm::json::Object frameObject(const Frame &frame);
    int64_t reference(Reference reference);

    std::string enginePath(llvm::StringRef clientPath) const;
    void forgetStop();

    Send send_;
    Factory factory_;
    std::function<void()> wake_;

    std::mutex eventLock_;
    std::vector<Event> events_;
    size_t pendingOutput_ = 0; // bytes of the queued output
    bool outputDropped_ = false;

    int64_t sequence_ = 0;
    bool linesStartAt1_ = true;
    bool columnsStartAt1_ = true;
    bool configured_ = false;
    bool stopped_ = false; // the client has been told so
    bool ended_ = false;
    bool finished_ = false;
    std::string directory_; // the program's working directory
    std::string panic_;     // the message of the current panic stop
    std::vector<Thread> lastThreads_;
    std::vector<Reference> references_;
    std::map<uint64_t, std::vector<Frame>> stacks_; // of the current stop

    std::unique_ptr<Debugger> debugger_; // last: destroyed before what its callbacks use
};

// `saqut dap`: the adapter over stdin and stdout; the process exit code.
int runDebugAdapter();

} // namespace saqut::debugger
