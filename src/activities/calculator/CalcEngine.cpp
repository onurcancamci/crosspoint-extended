#include "CalcEngine.h"

#include <cmath>
#include <cstring>

#include "CalcEval.h"
#include "CalcSolver.h"

namespace calc {
namespace {

struct WorkspaceLive {
  bool lists[kMaxListSlots] = {};
  bool matrices[kMaxMatrixSlots] = {};
  bool units[kMaxUnitSlots] = {};
  bool texts[kMaxTextSlots] = {};
  bool cas = false;

  void markValue(const Value& value, const ValueWorkspace& workspace, const int depth = 0) {
    if (depth > 16) return;
    switch (value.kind) {
      case ValueKind::List: {
        const uint16_t slot = value.payload.handle;
        if (slot >= static_cast<uint16_t>(workspace.listCount) || lists[slot]) return;
        lists[slot] = true;
        const ValueList* list = workspace.listAt(slot);
        if (list != nullptr) {
          for (int i = 0; i < list->length; ++i) markValue(list->values()[i], workspace, depth + 1);
        }
        return;
      }
      case ValueKind::Matrix: {
        const uint16_t slot = value.payload.handle;
        if (slot >= static_cast<uint16_t>(workspace.matrixCount) || matrices[slot]) return;
        matrices[slot] = true;
        const ValueMatrix* matrix = workspace.matrixAt(slot);
        if (matrix != nullptr) {
          for (int i = 0; i < matrix->rows * matrix->cols; ++i) {
            markValue(matrix->values()[i], workspace, depth + 1);
          }
        }
        return;
      }
      case ValueKind::Unit:
        if (value.payload.handle < static_cast<uint16_t>(workspace.unitCount)) {
          units[value.payload.handle] = true;
        }
        return;
      case ValueKind::Text:
        if (value.payload.handle < static_cast<uint16_t>(workspace.textCount)) {
          texts[value.payload.handle] = true;
        }
        return;
      case ValueKind::Symbolic:
        cas = true;
        return;
      default:
        return;
    }
  }
};

void compactWorkspace(EvalContext& context) {
  ValueWorkspace& workspace = context.workspace;
  WorkspaceLive live;
  for (int i = 0; i < context.variableCount; ++i) live.markValue(context.variables[i].value, workspace);
  if (context.ansValue.kind == ValueKind::Symbolic && !live.cas) {
    context.ansValue = Value::real(context.ans);
  } else {
    live.markValue(context.ansValue, workspace);
  }

  int listMap[kMaxListSlots];
  for (int i = 0; i < kMaxListSlots; ++i) listMap[i] = -1;
  int matrixMap[kMaxMatrixSlots];
  for (int i = 0; i < kMaxMatrixSlots; ++i) matrixMap[i] = -1;
  int unitMap[kMaxUnitSlots];
  for (int i = 0; i < kMaxUnitSlots; ++i) unitMap[i] = -1;
  int textMap[kMaxTextSlots];
  for (int i = 0; i < kMaxTextSlots; ++i) textMap[i] = -1;
  int newListCount = 0;
  for (int old = 0; old < workspace.listCount; ++old) {
    if (!live.lists[old]) {
      workspace.lists[old] = ValueList{};
      continue;
    }
    if (newListCount != old) workspace.lists[newListCount] = std::move(workspace.lists[old]);
    listMap[old] = newListCount++;
  }
  workspace.listCount = newListCount;
  int newMatrixCount = 0;
  for (int old = 0; old < workspace.matrixCount; ++old) {
    if (!live.matrices[old]) {
      workspace.matrices[old] = ValueMatrix{};
      continue;
    }
    if (newMatrixCount != old) workspace.matrices[newMatrixCount] = std::move(workspace.matrices[old]);
    matrixMap[old] = newMatrixCount++;
  }
  workspace.matrixCount = newMatrixCount;
  int newUnitCount = 0;
  for (int old = 0; old < workspace.unitCount; ++old) {
    if (!live.units[old]) continue;
    if (newUnitCount != old) workspace.units[newUnitCount] = workspace.units[old];
    unitMap[old] = newUnitCount++;
  }
  workspace.unitCount = newUnitCount;
  int newTextCount = 0;
  for (int old = 0; old < workspace.textCount; ++old) {
    if (!live.texts[old]) continue;
    if (newTextCount != old) workspace.texts[newTextCount] = workspace.texts[old];
    textMap[old] = newTextCount++;
  }
  workspace.textCount = newTextCount;
  if (!live.cas) workspace.cas.reset();

  bool rewrittenLists[kMaxListSlots] = {};
  bool rewrittenMatrices[kMaxMatrixSlots] = {};
  struct Rewriter {
    ValueWorkspace& workspace;
    const int* listMap;
    const int* matrixMap;
    const int* unitMap;
    const int* textMap;
    bool* rewrittenLists;
    bool* rewrittenMatrices;

    void rewriteValue(Value& value, const int depth = 0) {
      if (depth > 16) return;
      switch (value.kind) {
        case ValueKind::List: {
          const int old = value.payload.handle;
          if (old < 0 || old >= kMaxListSlots || listMap[old] < 0) return;
          value.payload.handle = static_cast<uint16_t>(listMap[old]);
          if (rewrittenLists[old]) return;
          rewrittenLists[old] = true;
          ValueList* list = workspace.listAt(static_cast<uint16_t>(listMap[old]));
          if (list != nullptr) {
            for (int i = 0; i < list->length; ++i) rewriteValue(list->values()[i], depth + 1);
          }
          return;
        }
        case ValueKind::Matrix: {
          const int old = value.payload.handle;
          if (old < 0 || old >= kMaxMatrixSlots || matrixMap[old] < 0) return;
          value.payload.handle = static_cast<uint16_t>(matrixMap[old]);
          if (rewrittenMatrices[old]) return;
          rewrittenMatrices[old] = true;
          ValueMatrix* matrix = workspace.matrixAt(static_cast<uint16_t>(matrixMap[old]));
          if (matrix != nullptr) {
            for (int i = 0; i < matrix->rows * matrix->cols; ++i) {
              rewriteValue(matrix->values()[i], depth + 1);
            }
          }
          return;
        }
        case ValueKind::Unit:
          if (value.payload.handle < kMaxUnitSlots)
            value.payload.handle = static_cast<uint16_t>(unitMap[value.payload.handle]);
          return;
        case ValueKind::Text:
          if (value.payload.handle < kMaxTextSlots)
            value.payload.handle = static_cast<uint16_t>(textMap[value.payload.handle]);
          return;
        default:
          return;
      }
    }
  } rewriter{workspace, listMap, matrixMap, unitMap, textMap, rewrittenLists, rewrittenMatrices};
  rewriter.rewriteValue(context.ansValue);
  for (int i = 0; i < context.variableCount; ++i) rewriter.rewriteValue(context.variables[i].value);
}

void copyName(char* destination, const size_t capacity, const char* source, const int length) {
  if (destination == nullptr || capacity == 0) return;
  destination[0] = '\0';
  if (source == nullptr || length <= 0) return;
  const size_t count = static_cast<size_t>(length) < capacity - 1 ? static_cast<size_t>(length) : capacity - 1;
  std::memcpy(destination, source, count);
  destination[count] = '\0';
}

}  // namespace

bool EvalContext::getVariable(const uint32_t symbol, double& out) const {
  for (int i = 0; i < variableCount; ++i) {
    if (variables[i].symbol == symbol && variables[i].name[0] == '\0') {
      CalcError error = CalcError::None;
      if (!scalarToDouble(variables[i].value, out, error)) return false;
      return true;
    }
  }
  for (int i = 0; i < variableCount; ++i) {
    if (variables[i].symbol == symbol) {
      CalcError error = CalcError::None;
      if (!scalarToDouble(variables[i].value, out, error)) return false;
      return true;
    }
  }
  return false;
}

Variable* EvalContext::findVariable(const char* name, const int length, const uint32_t symbol) {
  for (int i = 0; i < variableCount; ++i) {
    if (length > 0 && name != nullptr) {
      if (static_cast<int>(std::strlen(variables[i].name)) == length &&
          std::memcmp(variables[i].name, name, static_cast<size_t>(length)) == 0) {
        return &variables[i];
      }
    } else if (symbol != 0 && variables[i].symbol == symbol) {
      return &variables[i];
    }
  }
  if (symbol != 0) {
    for (int i = 0; i < variableCount; ++i) {
      if (variables[i].symbol == symbol) return &variables[i];
    }
  }
  return nullptr;
}

bool EvalContext::getVariableValue(const char* name, const int length, const uint32_t symbol, Value& out) const {
  for (int i = 0; i < variableCount; ++i) {
    if (length > 0 && name != nullptr) {
      if (static_cast<int>(std::strlen(variables[i].name)) == length &&
          std::memcmp(variables[i].name, name, static_cast<size_t>(length)) == 0) {
        out = variables[i].value;
        return true;
      }
    } else if (symbol != 0 && variables[i].symbol == symbol) {
      out = variables[i].value;
      return true;
    }
  }
  if (symbol != 0) {
    for (int i = 0; i < variableCount; ++i) {
      if (variables[i].symbol == symbol) {
        out = variables[i].value;
        return true;
      }
    }
  }
  return false;
}

bool EvalContext::setVariable(const uint32_t symbol, const double value) {
  Value typed = Value::real(value);
  char name[2] = {0, 0};
  if (symbol > 0 && symbol < 128) {
    name[0] = static_cast<char>(symbol);
    return setVariableValue(name, 1, symbol, typed);
  }
  return setVariableValue(nullptr, 0, symbol, typed);
}

bool EvalContext::setVariableValue(const char* name, const int length, const uint32_t symbol, const Value& value) {
  Variable* existing = findVariable(name, length, symbol);
  if (existing != nullptr) {
    existing->value = value;
    return true;
  }
  if (variableCount >= kMaxVariables) return false;
  Variable& variable = variables[variableCount++];
  variable = Variable{};
  variable.symbol = symbol;
  if (name != nullptr && length > 0) copyName(variable.name, sizeof(variable.name), name, length);
  variable.value = value;
  return true;
}

UserFunction* EvalContext::findFunction(const char* name, const int length) {
  if (name == nullptr || length <= 0) return nullptr;
  for (int i = 0; i < functionCount; ++i) {
    if (!functions[i].used) continue;
    if (static_cast<int>(std::strlen(functions[i].name)) == length &&
        std::memcmp(functions[i].name, name, static_cast<size_t>(length)) == 0) {
      return &functions[i];
    }
  }
  return nullptr;
}

bool EvalContext::defineFunction(const char* name, const int length, const char* params[], const int paramCount,
                                 const char* body, const int bodyLength) {
  if (name == nullptr || length <= 0 || length > kMaxNameLength || paramCount < 0 || paramCount > kMaxFunctionParams ||
      body == nullptr || bodyLength < 0 || bodyLength > kMaxUserBodyBytes) {
    return false;
  }
  UserFunction* target = findFunction(name, length);
  if (target == nullptr) {
    if (functionCount >= kMaxUserFunctions) return false;
    target = &functions[functionCount++];
    *target = UserFunction{};
    target->used = true;
    copyName(target->name, sizeof(target->name), name, length);
  }
  target->paramCount = static_cast<uint8_t>(paramCount);
  for (int i = 0; i < paramCount; ++i) {
    target->params[i][0] = '\0';
    if (params[i] != nullptr)
      copyName(target->params[i], sizeof(target->params[i]), params[i], static_cast<int>(std::strlen(params[i])));
  }
  copyName(target->body, sizeof(target->body), body, bodyLength);
  return true;
}

bool evaluateNode(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, double& value, ErrorInfo& error) {
  Value typed;
  if (!evaluateValueNode(ast, nodeIndex, context, typed, error)) return false;
  CalcError code = CalcError::None;
  if (!scalarToDouble(typed, value, code)) {
    error = ErrorInfo{code, -1};
    return false;
  }
  return true;
}

bool evaluateStatement(const char* text, const int length, EvalContext& context, Ast& ast, EngineResult& result) {
  result = EngineResult{};
  compactWorkspace(context);
  ParsedStatement statement;
  if (!parseStatement(text, length, ast, statement)) {
    result.error = statement.error;
    return false;
  }
  result.kind = statement.kind;
  if (statement.kind == StatementKind::Solve) {
    if (!solveStatement(ast, statement.root, context, result)) return false;
    if (result.rootCount > 0) {
      context.ans = result.roots[0];
      context.ansValue = Value::real(result.roots[0]);
    } else if (result.complexRootCount > 0) {
      context.ans = result.complexRoots[0].real;
      context.ansValue = Value::complex(result.complexRoots[0]);
    }
    return true;
  }
  if (statement.kind == StatementKind::FunctionDefinition) {
    if (statement.functionNode >= ast.count) {
      result.error = ErrorInfo{CalcError::Syntax, -1};
      return false;
    }
    const Node& header = ast.nodes[statement.functionNode];
    const char* functionName = astName(ast, header.nameOffset, header.nameLength);
    char paramStorage[kMaxFunctionParams][kMaxNameLength + 1] = {};
    const char* params[kMaxFunctionParams] = {};
    int paramCount = 0;
    for (uint8_t arg = header.a; arg != kNoNode; arg = ast.nodes[arg].next) {
      if (paramCount >= kMaxFunctionParams) break;
      const Node& param = ast.nodes[arg];
      const char* paramName = astName(ast, param.nameOffset, param.nameLength);
      if (paramName == nullptr || param.nameLength == 0) {
        result.error = ErrorInfo{CalcError::InvalidVariable, param.position};
        return false;
      }
      copyName(paramStorage[paramCount], sizeof(paramStorage[paramCount]), paramName, param.nameLength);
      params[paramCount] = paramStorage[paramCount];
      ++paramCount;
    }
    const char* body = text + statement.bodyStart;
    if (!context.defineFunction(functionName, header.nameLength, params, paramCount, body, statement.bodyLength)) {
      result.error = ErrorInfo{CalcError::TooComplex, header.position};
      return false;
    }
    copyName(result.assignName, sizeof(result.assignName), functionName, header.nameLength);
    result.resultValue = Value::boolean(true);
    result.value = 1.0;
    result.ok = true;
    return true;
  }

  Value value;
  ErrorInfo error;
  if (!evaluateValueNode(ast, statement.root, context, value, error)) {
    result.error = error;
    return false;
  }
  if (statement.kind == StatementKind::Assignment) {
    const char* name = astName(ast, statement.assignNameOffset, statement.assignNameLength);
    if (!context.setVariableValue(name, statement.assignNameLength, statement.assignSymbol, value)) {
      result.error = ErrorInfo{CalcError::TooManyVariables, statement.assignPosition};
      return false;
    }
    result.assignSymbol = statement.assignSymbol;
    copyName(result.assignName, sizeof(result.assignName), name, statement.assignNameLength);
  }
  context.ansValue = value;
  CalcError scalarCode = CalcError::None;
  double scalar = 0.0;
  if (scalarToDouble(value, scalar, scalarCode)) {
    context.ans = scalar;
    result.value = scalar;
  } else if (value.kind == ValueKind::Complex) {
    context.ans = value.payload.complex.real;
    result.value = value.payload.complex.real;
  } else {
    result.value = 0.0;
  }
  result.resultValue = value;
  result.ok = true;
  return true;
}

}  // namespace calc
