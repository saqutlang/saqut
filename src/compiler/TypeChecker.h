// Type checking and name resolution (issue #312). One pass over the syntax tree: it declares the
// functions, types every expression (stored in TypedProgram::types) and reports diagnostics. The
// HIR emitter runs only when this stage reported no error. No implicit conversions anywhere: types
// must match exactly; bare integer/double literals take their type from the context (#309 round 3).
#pragma once

#include "compiler/check/BodyChecker.h"
#include "compiler/check/ModuleDeclarer.h"
#include "compiler/check/TypeDeclarer.h"

namespace saqut::compiler {

class TypeChecker {
  public:
    TypeChecker(frontend::DiagnosticSink &sink, TypedProgram &program);
    // `program.modules` is filled (file, unit, importTargets); [0] is the entry file.
    void check();

  private:
    // The passes of check(), in order. False: nothing after it may run.
    bool declareTypes();
    void declareValues();
    void checkBodies();
    void checkBody(FunctionInfo &info);
    // CheckStandard.cpp: the std bodies that were put off and that the program reaches.
    void checkReachedStandard();
    std::vector<const FunctionInfo *> markUsedStandardBlocks(); // CheckStandard.cpp
    void checkWholeProgram();

    CheckContext context_;
    TypedProgram &program_ = context_.program;
    ModuleScope *&module_ = context_.module;
    UseGraphRecorder uses_{context_};
    TypeResolver types_{context_};
    StandardLibrary standard_{context_, types_};
    TypeDeclarer declarer_{context_, types_};
    ModuleDeclarer modules_{context_, types_, declarer_, standard_};
    BodyChecker bodies_{context_, types_, uses_, standard_};
};

} // namespace saqut::compiler
