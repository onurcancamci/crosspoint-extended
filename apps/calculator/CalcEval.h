#pragma once

#include "CalcEngine.h"

namespace calc {

bool scalarToDouble(const Value& value, double& out, CalcError& error);
bool valueToComplex(const Value& value, ComplexNumber& out, CalcError& error);
bool makeComplexResult(const ComplexNumber& value, Value& out, CalcError& error);
bool convertUnitValue(const Value& source, const Value& target, ValueWorkspace& workspace, Value& out,
                      CalcError& error);
int64_t integerFromValue(const Value& value, bool& ok);

}  // namespace calc
