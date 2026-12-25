// HIR generation (issue #312): turns a type-checked program into a HeavyIR module through the
// Builder (#310). RC follows docs/heavyir-ownership.md: reference values (string, array, struct)
// are counted; every owned (+1) value is either moved into a variable/container/return value or
// released. The value model is in emit/EmitValues.h; each concern is a class in emit/, and this
// one owns them, connects them and runs them in order.
#pragma once

#include "compiler/emit/ArrayEmitter.h"
#include "compiler/emit/BodyEmitter.h"
#include "compiler/emit/CallEmitter.h"
#include "compiler/emit/CallSiteEmitter.h"
#include "compiler/emit/CallbackEmitter.h"
#include "compiler/emit/CastEmitter.h"
#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/ChoiceEmitter.h"
#include "compiler/emit/ClassDeclarations.h"
#include "compiler/emit/ConstructorEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountedLoopEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/EmitterContext.h"
#include "compiler/emit/ErrorEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/ExternEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/ForEachEmitter.h"
#include "compiler/emit/ForeignEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/GlobalEmitter.h"
#include "compiler/emit/HandleEmitter.h"
#include "compiler/emit/IntrinsicEmitter.h"
#include "compiler/emit/LambdaEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/LockEmitter.h"
#include "compiler/emit/LockGuardEmitter.h"
#include "compiler/emit/LoopEmitter.h"
#include "compiler/emit/MemberEmitter.h"
#include "compiler/emit/ObjectEmitter.h"
#include "compiler/emit/OperatorEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/OwnedParameterAnalysis.h"
#include "compiler/emit/ParameterEmitter.h"
#include "compiler/emit/ReachabilityAnalysis.h"
#include "compiler/emit/ResultEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/SpawnEmitter.h"
#include "compiler/emit/StatementEmitter.h"
#include "compiler/emit/StringEmitter.h"
#include "compiler/emit/StringLoopEmitter.h"
#include "compiler/emit/StructEmitter.h"
#include "compiler/emit/SwitchEmitter.h"
#include "compiler/emit/TextEmitter.h"
#include "compiler/emit/TransferEmitter.h"
#include "compiler/emit/TypeEmitter.h"

namespace saqut::compiler {

class HirEmitter {
  public:
    HirEmitter(const TypedProgram &program, hir::Module &module, bool forDebugger);
    // Emits every function and the `main` wrapper; the caller runs hir::verify afterwards.
    void emit();

  private:
    emit::EmitterContext context_;
    emit::TypeEmitter types_{context_, optionals_};
    emit::OptionalEmitter optionals_{context_, types_};
    emit::ExternEmitter externs_{context_, types_};
    emit::ReachabilityAnalysis reachability_{context_};
    emit::CallSiteEmitter callSites_{context_, externs_, reachability_, types_};
    emit::FunctionDeclarations functions_{context_, callSites_, ownedAnalysis_, reachability_,
                                          types_};
    emit::ClassDeclarations classes_{context_, functions_, types_};
    emit::OwnedParameterAnalysis ownedAnalysis_{context_};
    emit::CountingEmitter counting_{context_, types_};
    emit::LocalEmitter locals_{context_, counting_, types_};
    emit::ScopeEmitter scopes_{context_, cells_, lambdas_, locks_, types_};
    emit::ParameterEmitter parameters_{context_, cells_, counting_, locals_};
    emit::FlowEmitter flow_{context_, scopes_, types_};
    emit::ExpressionEmitter expressions_{context_,  arrays_,    calls_,   casts_,     choices_,
                                         counting_, globals_,   lambdas_, lockGuard_, members_,
                                         objects_,  operators_, results_, scopes_,    structs_,
                                         switches_, transfers_, types_};
    emit::OperatorEmitter operators_{context_, counting_, expressions_, flow_, functions_, types_};
    emit::ConversionEmitter conversions_{context_, counting_, optionals_, types_};
    emit::CallEmitter calls_{context_,   arrays_,      callSites_, conversions_,
                             counting_,  expressions_, externs_,   foreign_,
                             functions_, intrinsics_,  lambdas_,   locals_,
                             lockGuard_, objects_,     results_,   types_};
    emit::ForeignEmitter foreign_{context_,   cells_,   conversions_, counting_, errors_,
                                  functions_, lambdas_, locals_,      scopes_,   types_};
    emit::ArrayEmitter arrays_{context_, conversions_, counting_,  expressions_, flow_,
                               locals_,  lockGuard_,   operators_, types_};
    emit::MemberEmitter members_{context_,  arrays_,    calls_,       callbacks_, conversions_,
                                 counting_, errors_,    expressions_, flow_,      functions_,
                                 handles_,  lockGuard_, objects_,     results_,   switches_,
                                 texts_,    types_};
    emit::StructEmitter structs_{context_,     constructors_, conversions_, counting_,  errors_,
                                 expressions_, lockGuard_,    operators_,   optionals_, types_};
    emit::ConstructorEmitter constructors_{context_,   conversions_, counting_,  expressions_,
                                           functions_, locals_,      operators_, parameters_,
                                           scopes_,    types_};
    emit::ObjectEmitter objects_{context_,    callSites_,   cells_,     constructors_, conversions_,
                                 counting_,   expressions_, functions_, handles_,      locks_,
                                 parameters_, transfers_,   types_};
    emit::CastEmitter casts_{context_, expressions_, strings_, types_};
    emit::StringEmitter strings_{context_, callSites_, counting_, externs_, functions_, types_};
    emit::IntrinsicEmitter intrinsics_{context_, callSites_,   conversions_, counting_,
                                       errors_,  expressions_, flow_,        handles_,
                                       strings_, texts_,       types_};
    emit::TextEmitter texts_{context_, counting_,  flow_,    locals_,
                             objects_, optionals_, strings_, types_};
    emit::HandleEmitter handles_{context_, conversions_, counting_, flow_, optionals_, types_};
    emit::ErrorEmitter errors_{context_, counting_, optionals_, types_};
    emit::ResultEmitter results_{context_,     conversions_, counting_, errors_,
                                 expressions_, flow_,        locals_,   optionals_,
                                 scopes_,      statements_,  types_};
    emit::ChoiceEmitter choices_{context_,   conversions_, counting_,   expressions_,
                                 flow_,      forEach_,     locals_,     loops_,
                                 optionals_, scopes_,      statements_, types_};
    emit::SwitchEmitter switches_{context_, conversions_, counting_, errors_,     expressions_,
                                  flow_,    locals_,      scopes_,   statements_, types_};
    emit::StatementEmitter statements_{
        context_,     arrays_,    cells_,   choices_, constructors_, conversions_, counting_,
        expressions_, flow_,      forEach_, globals_, lambdas_,      locals_,      locks_,
        loops_,       operators_, scopes_,  spawns_,  structs_,      switches_,    types_};
    emit::LoopEmitter loops_{context_, countedLoops_, expressions_, flow_, scopes_, statements_};
    emit::CountedLoopEmitter countedLoops_{context_, expressions_, flow_,
                                           scopes_,  statements_,  types_};
    emit::ForEachEmitter forEach_{context_, callSites_,  cells_,       counting_, expressions_,
                                  flow_,    functions_,  locals_,      objects_,  optionals_,
                                  scopes_,  statements_, stringLoops_, types_};
    emit::StringLoopEmitter stringLoops_{context_, cells_,  expressions_, externs_, flow_,
                                         locals_,  scopes_, statements_,  strings_, types_};
    emit::LambdaEmitter lambdas_{context_,   conversions_, counting_, expressions_,
                                 functions_, scopes_,      types_};
    emit::CellEmitter cells_{context_, counting_, lambdas_, locals_, scopes_, types_};
    emit::CallbackEmitter callbacks_{context_,   cells_,  counting_,  expressions_, flow_,
                                     functions_, locals_, optionals_, scopes_,      types_};
    emit::TransferEmitter transfers_{context_, callSites_, cells_,     counting_, expressions_,
                                     flow_,    handles_,   optionals_, scopes_,   types_};
    emit::SpawnEmitter spawns_{context_,   conversions_, counting_, expressions_,
                               functions_, transfers_,   types_};
    emit::LockEmitter locks_{context_,   callSites_, conversions_, counting_,  expressions_,
                             flow_,      functions_, handles_,     locals_,    lockGuard_,
                             optionals_, scopes_,    statements_,  transfers_, types_};
    emit::LockGuardEmitter lockGuard_{context_, counting_, handles_, locks_, types_};
    emit::GlobalEmitter globals_{context_,   conversions_, counting_,  expressions_,
                                 operators_, scopes_,      transfers_, types_};
    emit::BodyEmitter bodies_{context_, callSites_,  callbacks_, constructors_,  flow_,
                              foreign_, functions_,  globals_,   ownedAnalysis_, parameters_,
                              scopes_,  statements_, types_};
};

} // namespace saqut::compiler
