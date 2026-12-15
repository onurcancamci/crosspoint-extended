#pragma once

#include "CalcBuiltins.h"
#include "CalcParser.h"
#include "CalcValue.h"

namespace calc {

struct ValueWorkspace;

bool collectionBinary(BinaryOp op, const Value& left, const Value& right, ValueWorkspace& workspace, Value& out,
                      CalcError& error);
bool matrixPower(const Value& base, int64_t exponent, ValueWorkspace& workspace, Value& out, CalcError& error);
bool matrixBuiltin(FunctionId id, const Value* args, int argc, ValueWorkspace& workspace, Value& out, CalcError& error);
bool matrixSolveLinear(const Value& matrixValue, const Value& rhsValue, ValueWorkspace& workspace, Value& out,
                       CalcError& error);

}  // namespace calc
