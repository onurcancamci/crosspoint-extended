#pragma once

#include "CalcBuiltins.h"
#include "CalcValue.h"

namespace calc {

struct ValueWorkspace;

bool statsBuiltin(FunctionId id, const Value* args, int argc, ValueWorkspace& workspace, Value& out, CalcError& error);
bool numberTheoryBuiltin(FunctionId id, const Value* args, int argc, ValueWorkspace& workspace,
                         const NumberFormatSettings& settings, Value& out, CalcError& error);

}  // namespace calc
