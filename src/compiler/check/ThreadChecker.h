// What crosses a thread boundary (DECISIONS.md K-120, K-121): channels, `spawn`, `mutex`,
// `atomic`, `lock`, `shared<T>` and the globals spawned code may use.
#pragma once

#include "compiler/check/CheckContext.h"
#include "compiler/check/StandardLibrary.h"
#include "compiler/check/UseGraphRecorder.h"

#include <string>

namespace saqut::compiler {

class BodyChecker;

class ThreadChecker : private CheckerPart {
  public:
    explicit ThreadChecker(BodyChecker &check);

    Ty checkChannelCreation(const frontend::SyntaxNode &node);
    bool checkSendArgument(const frontend::SyntaxNode &call, Ty channel);
    void checkCallback(const frontend::SyntaxNode &call);
    bool rejectTransferKeywords(const frontend::SyntaxNode &call);
    void checkSpawn(const frontend::SyntaxNode &node);
    void checkThreadGlobals();
    Ty checkSyncCreation(const frontend::SyntaxNode &node);
    bool checkLock(const frontend::SyntaxNode &node);
    Ty checkShare(const frontend::SyntaxNode &node, Ty expected);
    // a read through a shared value is shared; `base` is the checked type of the object
    Ty throughShared(const frontend::SyntaxNode &object, Ty result) const;
    bool rejectSharedWrite(const frontend::SyntaxNode &target);

  private:
    TypedProgram::MutexMethods mutexMethodsOf(Ty mutex);

    BodyChecker &check_;
    TypeResolver &types_;
    UseGraphRecorder &uses_;
    StandardLibrary &standard_;
};

} // namespace saqut::compiler
