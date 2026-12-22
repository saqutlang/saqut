// The order of responses and events of the debug adapter, with a fake engine that calls its
// Listener from inside the calls (the earliest moment a real one could).
#include "debugger/DebugAdapter.h"
#include "debugger/Debuggee.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace saqut::debugger;
namespace json = llvm::json;

namespace {

int gChecks = 0, gFailures = 0;

void same(const std::string &got, const std::string &want, const std::string &what) {
    ++gChecks;
    if (got != want) {
        ++gFailures;
        std::printf("[FAIL] %s:\n  got  %s\n  want %s\n", what.c_str(), got.c_str(), want.c_str());
    }
}

// Every message the adapter sent and every engine call, in one line each.
std::string gLog;

void note(const std::string &text) { gLog += gLog.empty() ? text : " " + text; }

class Fake : public Debugger {
  public:
    explicit Fake(Listener &listener) : listener_(listener) {}
    ~Fake() override { note("(destroyed)"); }
    bool launch(const LaunchOptions &options, std::string &error) override {
        note("(launch)");
        listener_.output("compiler says\n", true);
        error = "bad program";
        return options.program != "bad.sqt";
    }
    std::vector<Breakpoint> setBreakpoints(const std::string &path,
                                           const std::vector<unsigned> &lines) override {
        note("(breakpoints " + path + " " + std::to_string(lines.size()) + ")");
        return {};
    }
    void resume() override {
        note("(resume)");
        listener_.output("a", false);
        listener_.output("b", false);
        Stop stop;
        stop.thread = 1;
        listener_.stopped(stop);
    }
    void pause() override { note("(pause)"); }
    void stepOver(uint64_t) override {
        note("(step)");
        listener_.output("c", false);
        listener_.exited(3);
    }
    void stepInto(uint64_t thread) override { stepOver(thread); }
    void stepOut(uint64_t thread) override { stepOver(thread); }
    void terminate() override { listener_.exited(137); }
    std::vector<Thread> threads() override { return {{1, "main", "running"}}; }
    std::vector<Frame> stack(uint64_t) override { return {}; }
    std::vector<Variable> locals(uint64_t) override { return {}; }
    std::vector<Variable> children(uint64_t, uint64_t, uint64_t) override { return {}; }
    std::optional<Variable> evaluate(uint64_t, const std::string &, std::string &) override {
        return std::nullopt;
    }
    MemoryUse memoryUse() override { return {}; }

  private:
    Listener &listener_;
};

void log(const json::Value &message) {
    const json::Object &object = *message.getAsObject();
    if (object.getString("type") == llvm::StringRef("event")) {
        std::string text = object.getString("event")->str();
        if (text == "output")
            text += ":" + object.getObject("body")->getString("output")->trim().str();
        note(text);
    } else
        note((*object.getBoolean("success") ? "ok:" : "fail:") +
             object.getString("command")->str());
}

// The log of one request and of the events that are waiting afterwards.
std::string run(DebugAdapter &adapter, const std::string &command,
                json::Object arguments = json::Object()) {
    gLog.clear();
    adapter.handle(json::Object{{"type", "request"},
                                {"seq", 1},
                                {"command", command},
                                {"arguments", std::move(arguments)}});
    adapter.deliverEvents();
    return gLog;
}

DebugAdapter::Factory fake() {
    return [](Listener &listener) { return std::make_unique<Fake>(listener); };
}

void testOrder() {
    int woken = 0;
    DebugAdapter adapter(log, fake(), [&] { ++woken; });
    same(run(adapter, "initialize"), "ok:initialize", "initialize");
    same(run(adapter, "launch", json::Object{{"program", "bad.sqt"}}),
         "(launch) (destroyed) fail:launch", "a failed launch drops what the compiler printed");
    same(run(adapter, "launch", json::Object{{"program", "a.sqt"}}),
         "(launch) ok:launch initialized output:compiler says",
         "launch: response, initialized, then output; nothing runs yet");
    same(run(adapter, "setBreakpoints",
             json::Object{{"source", json::Object{{"path", "saqut-std:/array.sqt"}}},
                          {"breakpoints", json::Array{json::Object{{"line", 1}}}}}),
         "(breakpoints std/array.sqt 1) ok:setBreakpoints", "a standard source");
    same(run(adapter, "continue"), "ok:continue", "continue before configurationDone");
    same(run(adapter, "configurationDone"), "ok:configurationDone (resume) output:ab stopped",
         "configurationDone runs");
    same(run(adapter, "configurationDone"), "ok:configurationDone", "only once");
    same(run(adapter, "continue", json::Object{{"threadId", 1}}),
         "ok:continue (resume) output:ab stopped", "continue: the response comes first");
    same(run(adapter, "next", json::Object{{"threadId", 1}}),
         "ok:next (step) continued output:c exited terminated", "step to the end");
    same(run(adapter, "stackTrace", json::Object{{"threadId", 1}}), "fail:stackTrace",
         "after the end");
    same(run(adapter, "disconnect"), "(destroyed) ok:disconnect", "disconnect");
    same(adapter.finished() ? "yes" : "no", "yes", "finished");
    same(woken > 0 ? "yes" : "no", "yes", "events wake the loop");
}

void testOutputLimit() {
    std::string sent;
    DebugAdapter adapter(
        [&](json::Value message) {
            sent += message.getAsObject()->getObject("body")->getString("output")->str();
        },
        fake());
    std::string chunk(1 << 20, 'x');
    for (int i = 0; i < 20; ++i)
        adapter.output(chunk, false);
    adapter.deliverEvents();
    same(std::to_string(sent.size() < (5u << 20)), "1", "queued output is bounded");
    same(sent.find("[output dropped]") != std::string::npos ? "yes" : "no", "yes", "and says so");
    sent.clear();
    adapter.output("later", false);
    adapter.deliverEvents();
    same(sent, "later", "output goes on after a delivery");
}

} // namespace

int main(int argc, char **argv) {
    if (int code = 0; runDebuggeeIfRequested(argc, argv, code))
        return code;
    testOrder();
    testOutputLimit();
    std::printf("%d debug adapter checks, %d failed\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
