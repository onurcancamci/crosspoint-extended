#pragma once

#include "CalcEngine.h"

namespace calc {

bool evaluateCalculusBuiltin(FunctionId id, const Ast& ast, uint8_t firstArg, int argc, EvalContext& context,
                             Value& out, ErrorInfo& error);

}  // namespace calc
