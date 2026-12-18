#pragma once

#include "CalcEngine.h"

namespace calc {

// Solves a parsed top-level solve(...) call in place, filling result.roots and
// result.rootVariables. Returns false and sets result.error on failure.
bool solveStatement(const Ast& ast, uint8_t solveCallNode, EvalContext& context, EngineResult& result);

}  // namespace calc
