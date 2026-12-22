// Internal to the HeavyIR verifier: the state of one instruction check and the rule of every
// instruction. The rules are grouped by family in the Verifier<Family>.cpp files.
#pragma once

#include "heavyir/HIR.h"
#include "heavyir/VerifierReport.h"

#include <cstddef>
#include <string>
#include <unordered_map>

namespace saqut::hir::verification {

using InstructionPositions = std::unordered_map<const Instruction *, size_t>;

// What a rule sees of the instruction it checks.
struct InstructionCheck {
    Report &report;
    TypeContext &types;
    const Function *function; // the function being verified
    const Block *block; // nullptr: a $variable initial instruction (there is no %temporary yet)
    const Instruction &instruction;
    size_t position; // index of the instruction in its block
    std::string name;

    void error(const std::string &message) { report.at(&instruction, block, message); }
    void require(bool holds, const std::string &message) {
        if (!holds)
            error(name + ": " + message);
    }
    void operandType(size_t index, const Type *type, const char *what) {
        if (index < instruction.ops.size() && instruction.ops[index]->type != type)
            error(name + ": " + what + " has type " + instruction.ops[index]->type->str() +
                  ", expected " + type->str());
    }
};

// Operands and destination first (the same for every instruction), then the rule of the opcode.
void verifyInstruction(InstructionCheck &check, const InstructionPositions &positions);

void checkArithmetic(InstructionCheck &check);
void checkNegation(InstructionCheck &check);
void checkWrappingArithmetic(InstructionCheck &check);
void checkBitOperation(InstructionCheck &check);
void checkNot(InstructionCheck &check);
void checkShift(InstructionCheck &check);
void checkEquality(InstructionCheck &check);
void checkOrdering(InstructionCheck &check);
void checkConversion(InstructionCheck &check);
void checkWrappingConversion(InstructionCheck &check);
void checkCopy(InstructionCheck &check);
void checkSelect(InstructionCheck &check);
void checkConstruction(InstructionCheck &check);
void checkFieldAccess(InstructionCheck &check);
void checkGlobalAccess(InstructionCheck &check);
void checkOptional(InstructionCheck &check);
void checkInit(InstructionCheck &check);
void checkRetainRelease(InstructionCheck &check);
void checkStringLength(InstructionCheck &check);
void checkBytesFind(InstructionCheck &check);
void checkStringSetLetters(InstructionCheck &check);
void checkStringPair(InstructionCheck &check);
void checkStringIndex(InstructionCheck &check);
void checkStringNew(InstructionCheck &check);
void checkStringSetByte(InstructionCheck &check);
void checkBytesCopy(InstructionCheck &check);
void checkArrayNew(InstructionCheck &check);
void checkArrayNewUninit(InstructionCheck &check);
void checkArrayNewZero(InstructionCheck &check);
void checkArrayLength(InstructionCheck &check);
void checkArrayGet(InstructionCheck &check);
void checkArraySet(InstructionCheck &check);
void checkArrayPush(InstructionCheck &check);
void checkArrayPop(InstructionCheck &check);
void checkArrayFill(InstructionCheck &check);
void checkArraySetLength(InstructionCheck &check);
void checkArrayReserve(InstructionCheck &check);
void checkFunctionReference(InstructionCheck &check);
void checkDirectCall(InstructionCheck &check);
void checkRuntimeCall(InstructionCheck &check);
void checkIndirectCall(InstructionCheck &check);
void checkBoundCall(InstructionCheck &check);
void checkTableCall(InstructionCheck &check);
void checkSafepoint(InstructionCheck &check);
void checkReturn(InstructionCheck &check);
void checkConditionalBranch(InstructionCheck &check);
void checkVariableReference(InstructionCheck &check);
void checkReferenceLoad(InstructionCheck &check);
void checkReferenceStore(InstructionCheck &check);
void checkBind(InstructionCheck &check);
void checkObjectView(InstructionCheck &check);
void checkAnyObject(InstructionCheck &check);
void checkReferenceBits(InstructionCheck &check);
void checkWeak(InstructionCheck &check);

} // namespace saqut::hir::verification
