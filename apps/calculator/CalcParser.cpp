#include "CalcParser.h"

#include <cmath>
#include <cstring>

#include "CalcLexer.h"
#include "CalcRational.h"

namespace calc {
namespace {

bool isRelationToken(const TokenKind kind) {
  return kind == TokenKind::Equal || kind == TokenKind::Less || kind == TokenKind::Greater ||
         kind == TokenKind::LessEqual || kind == TokenKind::GreaterEqual || kind == TokenKind::NotEqual;
}

RelationOp relationOpFor(const TokenKind kind) {
  switch (kind) {
    case TokenKind::Less:
      return RelationOp::Less;
    case TokenKind::Greater:
      return RelationOp::Greater;
    case TokenKind::LessEqual:
      return RelationOp::LessEqual;
    case TokenKind::GreaterEqual:
      return RelationOp::GreaterEqual;
    case TokenKind::NotEqual:
      return RelationOp::NotEqual;
    default:
      return RelationOp::Equal;
  }
}

bool wordEquals(const char* name, const int length, const char* word) {
  if (name == nullptr || word == nullptr) return false;
  const int wordLength = static_cast<int>(std::strlen(word));
  return length == wordLength && std::memcmp(name, word, static_cast<size_t>(length)) == 0;
}

bool tokenIsWord(const Token& token, const char* word) {
  return token.kind == TokenKind::Identifier && wordEquals(token.name, token.nameLength, word);
}

bool isKeywordName(const char* name, const int length) {
  return wordEquals(name, length, "and") || wordEquals(name, length, "or") || wordEquals(name, length, "xor") ||
         wordEquals(name, length, "not") || wordEquals(name, length, "to");
}

bool isReservedAssignmentName(const char* name, const int length) {
  if (name == nullptr) return false;
  ConstantId constant = ConstantId::Pi;
  if (findConstant(name, length, constant)) return true;
  return isKeywordName(name, length);
}

class Parser {
 public:
  Parser(const char* text, const int length, Ast& ast) : lexer_(text, length), text_(text), ast_(ast) { advance(); }

  bool parse(ParsedStatement& out) {
    ast_.count = 0;
    ast_.nameUsed = 0;
    ast_.root = kNoNode;
    out = ParsedStatement{};
    const uint8_t node = parseExpression(false);
    if (failed_) {
      out.error = error_;
      return false;
    }

    if (current_.kind == TokenKind::Equal) {
      if (node >= ast_.count) {
        fail(CalcError::Syntax, current_.position);
        out.error = error_;
        return false;
      }
      const Node& left = ast_.nodes[node];
      if (left.kind == NodeKind::Variable) {
        const char* name = astName(ast_, left.nameOffset, left.nameLength);
        if (isReservedAssignmentName(name, left.nameLength)) {
          fail(CalcError::InvalidAssignment, current_.position);
          out.error = error_;
          return false;
        }
        out.assignSymbol = left.symbol;
        out.assignNameOffset = left.nameOffset;
        out.assignNameLength = left.nameLength;
        out.assignPosition = left.position;
        advance();
        const uint8_t rhs = parseExpression(false);
        if (failed_ || !expectEnd()) {
          out.error = error_;
          return false;
        }
        out.kind = StatementKind::Assignment;
        out.root = rhs;
        out.ok = true;
        return true;
      }
      if (left.kind == NodeKind::UserCall) {
        const char* functionName = astName(ast_, left.nameOffset, left.nameLength);
        if (isReservedAssignmentName(functionName, left.nameLength)) {
          fail(CalcError::InvalidAssignment, current_.position);
          out.error = error_;
          return false;
        }
        int paramCount = 0;
        for (uint8_t arg = left.a; arg != kNoNode; arg = ast_.nodes[arg].next) {
          const Node& param = ast_.nodes[arg];
          if (param.kind != NodeKind::Variable || paramCount >= 4) {
            fail(CalcError::InvalidAssignment, param.position);
            out.error = error_;
            return false;
          }
          const char* paramName = astName(ast_, param.nameOffset, param.nameLength);
          if (paramName != nullptr && isReservedAssignmentName(paramName, param.nameLength)) {
            fail(CalcError::InvalidAssignment, param.position);
            out.error = error_;
            return false;
          }
          for (int i = 0; i < paramCount; ++i) {
            uint8_t earlier = left.a;
            for (int step = 0; step < i; ++step) earlier = ast_.nodes[earlier].next;
            const Node& earlierNode = ast_.nodes[earlier];
            if (param.nameLength == earlierNode.nameLength && param.nameLength > 0 &&
                std::memcmp(astName(ast_, param.nameOffset, param.nameLength),
                            astName(ast_, earlierNode.nameOffset, earlierNode.nameLength), param.nameLength) == 0) {
              fail(CalcError::InvalidAssignment, param.position);
              out.error = error_;
              return false;
            }
            if (param.nameLength == 0 && earlierNode.nameLength == 0 && param.symbol == earlierNode.symbol) {
              fail(CalcError::InvalidAssignment, param.position);
              out.error = error_;
              return false;
            }
          }
          ++paramCount;
        }
        out.assignNameOffset = left.nameOffset;
        out.assignNameLength = left.nameLength;
        out.functionNode = node;
        out.assignPosition = left.position;
        advance();
        const int bodyStart = current_.position;
        const uint8_t rhs = parseExpression(false);
        if (failed_ || !expectEnd()) {
          out.error = error_;
          return false;
        }
        out.bodyStart = static_cast<int16_t>(bodyStart);
        int bodyEnd = current_.position;
        while (bodyEnd > bodyStart && (text_[bodyEnd - 1] == ' ' || text_[bodyEnd - 1] == '\t')) --bodyEnd;
        out.bodyLength = static_cast<int16_t>(bodyEnd - bodyStart);
        out.kind = StatementKind::FunctionDefinition;
        out.root = rhs;
        out.ok = true;
        return true;
      }
      if (left.kind == NodeKind::Constant && left.op == static_cast<uint8_t>(ConstantId::Ans)) {
        fail(CalcError::InvalidAssignment, current_.position);
      } else if (left.kind == NodeKind::Constant) {
        fail(CalcError::InvalidAssignment, current_.position);
      } else {
        fail(CalcError::RelationNotAllowed, current_.position);
      }
      out.error = error_;
      return false;
    }

    if (isRelationToken(current_.kind)) {
      fail(CalcError::RelationNotAllowed, current_.position);
      out.error = error_;
      return false;
    }

    if (!expectEnd()) {
      out.error = error_;
      return false;
    }

    out.root = node;
    if (node < ast_.count && ast_.nodes[node].kind == NodeKind::Call &&
        ast_.nodes[node].op == static_cast<uint8_t>(FunctionId::Solve)) {
      out.kind = StatementKind::Solve;
    } else {
      out.kind = StatementKind::Expression;
    }
    out.ok = true;
    return true;
  }

 private:
  Lexer lexer_;
  const char* text_;
  Ast& ast_;
  Token current_;
  ErrorInfo error_;
  bool failed_ = false;
  int depth_ = 0;

  void advance() { current_ = lexer_.next(); }

  bool fail(const CalcError code, const int position) {
    if (!failed_) {
      failed_ = true;
      error_.code = code;
      error_.position = position;
    }
    return false;
  }

  bool expectEnd() {
    if (current_.kind == TokenKind::End) return true;
    fail(CalcError::Syntax, current_.position);
    return false;
  }

  bool expect(const TokenKind kind, const CalcError code) {
    if (current_.kind == kind) {
      advance();
      return true;
    }
    fail(code, current_.position);
    return false;
  }

  uint8_t makeNode(const NodeKind kind, const int position) {
    if (ast_.count >= kMaxAstNodes) {
      fail(CalcError::TooComplex, position);
      return kNoNode;
    }
    const uint8_t index = static_cast<uint8_t>(ast_.count++);
    Node& node = ast_.nodes[index];
    node = Node{};
    node.kind = kind;
    node.position = static_cast<int16_t>(position);
    return index;
  }

  uint8_t storeName(const char* name, const int length) {
    if (name == nullptr || length <= 0 || length > kMaxNameLength) {
      fail(CalcError::TooComplex, current_.position);
      return 0;
    }
    if (ast_.nameUsed + static_cast<uint16_t>(length) > kMaxAstNameBytes) {
      fail(CalcError::TooComplex, current_.position);
      return 0;
    }
    const uint16_t offset = ast_.nameUsed;
    std::memcpy(ast_.names + offset, name, static_cast<size_t>(length));
    ast_.nameUsed = static_cast<uint16_t>(ast_.nameUsed + length);
    return offset;
  }

  uint8_t makeUnary(const UnaryOp op, const uint8_t child, const int position) {
    const uint8_t index = makeNode(NodeKind::Unary, position);
    if (index == kNoNode) return kNoNode;
    ast_.nodes[index].op = static_cast<uint8_t>(op);
    ast_.nodes[index].a = child;
    return index;
  }

  uint8_t makeBinary(const BinaryOp op, const uint8_t left, const uint8_t right, const int position) {
    const uint8_t index = makeNode(NodeKind::Binary, position);
    if (index == kNoNode) return kNoNode;
    ast_.nodes[index].op = static_cast<uint8_t>(op);
    ast_.nodes[index].a = left;
    ast_.nodes[index].b = right;
    return index;
  }

  bool enter() {
    if (depth_ >= kMaxParseDepth) {
      fail(CalcError::TooComplex, current_.position);
      return false;
    }
    ++depth_;
    return true;
  }

  void leave() { --depth_; }

  uint8_t parseExpression(const bool allowEqualRelation) {
    if (!enter()) return kNoNode;
    uint8_t node = parseLogicalOr(allowEqualRelation);
    leave();
    return failed_ ? kNoNode : node;
  }

  uint8_t parseLogicalOr(const bool allowEqualRelation) {
    uint8_t node = parseLogicalXor(allowEqualRelation);
    if (failed_) return kNoNode;
    while (tokenIsWord(current_, "or")) {
      const int position = current_.position;
      advance();
      const uint8_t rhs = parseLogicalXor(allowEqualRelation);
      if (failed_) return kNoNode;
      node = makeBinary(BinaryOp::LogicalOr, node, rhs, position);
      if (node == kNoNode) return kNoNode;
    }
    return node;
  }

  uint8_t parseLogicalXor(const bool allowEqualRelation) {
    uint8_t node = parseLogicalAnd(allowEqualRelation);
    if (failed_) return kNoNode;
    while (tokenIsWord(current_, "xor")) {
      const int position = current_.position;
      advance();
      const uint8_t rhs = parseLogicalAnd(allowEqualRelation);
      if (failed_) return kNoNode;
      node = makeBinary(BinaryOp::LogicalXor, node, rhs, position);
      if (node == kNoNode) return kNoNode;
    }
    return node;
  }

  uint8_t parseLogicalAnd(const bool allowEqualRelation) {
    uint8_t node = parseComparison(allowEqualRelation);
    if (failed_) return kNoNode;
    while (tokenIsWord(current_, "and")) {
      const int position = current_.position;
      advance();
      const uint8_t rhs = parseComparison(allowEqualRelation);
      if (failed_) return kNoNode;
      node = makeBinary(BinaryOp::LogicalAnd, node, rhs, position);
      if (node == kNoNode) return kNoNode;
    }
    return node;
  }

  uint8_t parseComparison(const bool allowEqualRelation) {
    uint8_t node = parseShift();
    if (failed_) return kNoNode;
    if (isRelationToken(current_.kind)) {
      if (current_.kind == TokenKind::Equal && !allowEqualRelation) return node;
      const RelationOp op = relationOpFor(current_.kind);
      const int position = current_.position;
      advance();
      const uint8_t rhs = parseShift();
      if (failed_) return kNoNode;
      const uint8_t index = makeNode(NodeKind::Relation, position);
      if (index == kNoNode) return kNoNode;
      ast_.nodes[index].op = static_cast<uint8_t>(op);
      ast_.nodes[index].a = node;
      ast_.nodes[index].b = rhs;
      node = index;
    }
    return node;
  }

  uint8_t parseShift() {
    uint8_t node = parseConversion();
    if (failed_) return kNoNode;
    while (current_.kind == TokenKind::ShiftLeft || current_.kind == TokenKind::ShiftRight) {
      const bool left = current_.kind == TokenKind::ShiftLeft;
      const int position = current_.position;
      advance();
      const uint8_t rhs = parseConversion();
      if (failed_) return kNoNode;
      node = makeBinary(left ? BinaryOp::ShiftLeft : BinaryOp::ShiftRight, node, rhs, position);
      if (node == kNoNode) return kNoNode;
    }
    return node;
  }

  uint8_t parseConversion() {
    uint8_t node = parseAdditive();
    if (failed_) return kNoNode;
    while (tokenIsWord(current_, "to")) {
      const int position = current_.position;
      advance();
      const uint8_t rhs = parseAdditive();
      if (failed_) return kNoNode;
      const uint8_t index = makeNode(NodeKind::Convert, position);
      if (index == kNoNode) return kNoNode;
      ast_.nodes[index].a = node;
      ast_.nodes[index].b = rhs;
      node = index;
    }
    return node;
  }

  uint8_t parseAdditive() {
    uint8_t node = parseMultiplicative();
    if (failed_) return kNoNode;
    while (current_.kind == TokenKind::Plus || current_.kind == TokenKind::Minus) {
      const bool add = current_.kind == TokenKind::Plus;
      const int position = current_.position;
      advance();
      const uint8_t rhs = parseMultiplicative();
      if (failed_) return kNoNode;
      node = makeBinary(add ? BinaryOp::Add : BinaryOp::Subtract, node, rhs, position);
      if (node == kNoNode) return kNoNode;
    }
    return node;
  }

  bool startsImplicitFactor() const {
    if (current_.kind == TokenKind::Number || current_.kind == TokenKind::LParen) return true;
    if (current_.kind == TokenKind::Identifier) {
      if (isKeywordName(current_.name, current_.nameLength)) return false;
      return true;
    }
    return false;
  }

  uint8_t parseMultiplicative() {
    uint8_t node = parseUnary();
    if (failed_) return kNoNode;
    for (;;) {
      if (current_.kind == TokenKind::Star || current_.kind == TokenKind::Slash) {
        const bool multiply = current_.kind == TokenKind::Star;
        const int position = current_.position;
        advance();
        const uint8_t rhs = parseUnary();
        if (failed_) return kNoNode;
        node = makeBinary(multiply ? BinaryOp::Multiply : BinaryOp::Divide, node, rhs, position);
        if (node == kNoNode) return kNoNode;
      } else if (startsImplicitFactor()) {
        const int position = current_.position;
        const uint8_t rhs = parseUnary();
        if (failed_) return kNoNode;
        node = makeBinary(BinaryOp::Multiply, node, rhs, position);
        if (node == kNoNode) return kNoNode;
      } else {
        break;
      }
    }
    return node;
  }

  uint8_t parseUnary() {
    if (current_.kind == TokenKind::Plus) {
      advance();
      return parseUnary();
    }
    if (current_.kind == TokenKind::Minus) {
      const int position = current_.position;
      advance();
      const uint8_t child = parseUnary();
      if (failed_) return kNoNode;
      return makeUnary(UnaryOp::Negate, child, position);
    }
    if (tokenIsWord(current_, "not")) {
      const int position = current_.position;
      advance();
      const uint8_t child = parseUnary();
      if (failed_) return kNoNode;
      return makeUnary(UnaryOp::Not, child, position);
    }
    return parsePower();
  }

  uint8_t parsePower() {
    const uint8_t base = parsePostfix();
    if (failed_) return kNoNode;
    if (current_.kind != TokenKind::Caret) return base;
    const int position = current_.position;
    advance();
    const uint8_t exponent = parseUnary();
    if (failed_) return kNoNode;
    return makeBinary(BinaryOp::Power, base, exponent, position);
  }

  uint8_t parsePostfix() {
    uint8_t node = parsePrimary();
    if (failed_) return kNoNode;
    for (;;) {
      if (current_.kind == TokenKind::Bang || current_.kind == TokenKind::Percent) {
        const bool factorial = current_.kind == TokenKind::Bang;
        const int position = current_.position;
        advance();
        node = makeUnary(factorial ? UnaryOp::Factorial : UnaryOp::Percent, node, position);
        if (node == kNoNode) return kNoNode;
        continue;
      }
      if (current_.kind == TokenKind::LBracket) {
        const int position = current_.position;
        advance();
        if (current_.kind == TokenKind::Colon) {
          advance();
          uint8_t endNode = kNoNode;
          if (current_.kind != TokenKind::RBracket) {
            endNode = parseExpression(false);
            if (failed_) return kNoNode;
          }
          if (!expect(TokenKind::RBracket, CalcError::Syntax)) return kNoNode;
          const uint8_t sliceNode = makeNode(NodeKind::Slice, position);
          if (sliceNode == kNoNode) return kNoNode;
          ast_.nodes[sliceNode].a = node;
          ast_.nodes[sliceNode].b = kNoNode;
          ast_.nodes[sliceNode].symbol = endNode;
          node = sliceNode;
          continue;
        }
        const uint8_t first = parseExpression(false);
        if (failed_) return kNoNode;
        if (current_.kind == TokenKind::Colon) {
          advance();
          uint8_t endNode = kNoNode;
          if (current_.kind != TokenKind::RBracket) {
            endNode = parseExpression(false);
            if (failed_) return kNoNode;
          }
          if (!expect(TokenKind::RBracket, CalcError::Syntax)) return kNoNode;
          const uint8_t sliceNode = makeNode(NodeKind::Slice, position);
          if (sliceNode == kNoNode) return kNoNode;
          ast_.nodes[sliceNode].a = node;
          ast_.nodes[sliceNode].b = first;
          ast_.nodes[sliceNode].symbol = endNode;
          node = sliceNode;
          continue;
        }
        if (!expect(TokenKind::RBracket, CalcError::Syntax)) return kNoNode;
        const uint8_t indexNode = makeNode(NodeKind::Index, position);
        if (indexNode == kNoNode) return kNoNode;
        ast_.nodes[indexNode].a = node;
        ast_.nodes[indexNode].b = first;
        node = indexNode;
        continue;
      }
      break;
    }
    return node;
  }

  uint8_t parseArgumentList(uint8_t& firstArg, int& argc, const bool allowRelation, const bool allowSemicolon,
                            const int callPosition) {
    uint8_t lastArg = kNoNode;
    argc = 0;
    firstArg = kNoNode;
    bool hadComma = false;
    bool semicolonMode = false;
    if (current_.kind == TokenKind::RParen) return lastArg;
    for (;;) {
      const uint8_t arg = parseExpression(allowRelation);
      if (failed_) return kNoNode;
      if (argc == 0) {
        firstArg = arg;
      } else {
        ast_.nodes[lastArg].next = arg;
      }
      lastArg = arg;
      ++argc;
      if (argc > kMaxCallArgs) {
        fail(CalcError::TooComplex, current_.position);
        return kNoNode;
      }
      if (current_.kind == TokenKind::Comma) {
        if (semicolonMode) {
          fail(CalcError::Syntax, current_.position);
          return kNoNode;
        }
        hadComma = true;
        advance();
        continue;
      }
      if (current_.kind == TokenKind::Semicolon) {
        if (!allowSemicolon || hadComma) {
          fail(CalcError::Syntax, current_.position);
          return kNoNode;
        }
        semicolonMode = true;
        const int separator = current_.position;
        advance();
        if (current_.kind == TokenKind::RParen || current_.kind == TokenKind::End) {
          fail(CalcError::Syntax, separator);
          return kNoNode;
        }
        continue;
      }
      break;
    }
    (void)callPosition;
    return lastArg;
  }

  uint8_t parseCall(const FunctionId id, const int position) {
    if (current_.kind != TokenKind::LParen) {
      fail(CalcError::Syntax, current_.position);
      return kNoNode;
    }
    advance();
    uint8_t firstArg = kNoNode;
    int argc = 0;
    const bool isSolve = id == FunctionId::Solve;
    parseArgumentList(firstArg, argc, isSolve, isSolve, position);
    if (failed_) return kNoNode;
    if (!expect(TokenKind::RParen, CalcError::Syntax)) return kNoNode;

    const FunctionInfo* info = functionInfo(id);
    if (info == nullptr || argc < info->minArgs || argc > info->maxArgs) {
      fail(CalcError::ArgumentCount, position);
      return kNoNode;
    }

    const uint8_t call = makeNode(NodeKind::Call, position);
    if (call == kNoNode) return kNoNode;
    ast_.nodes[call].op = static_cast<uint8_t>(id);
    ast_.nodes[call].a = firstArg;
    return call;
  }

  uint8_t parseUserCall(const uint16_t nameOffset, const uint8_t nameLength, const int position) {
    if (current_.kind != TokenKind::LParen) {
      fail(CalcError::Syntax, current_.position);
      return kNoNode;
    }
    advance();
    uint8_t firstArg = kNoNode;
    int argc = 0;
    parseArgumentList(firstArg, argc, false, false, position);
    if (failed_) return kNoNode;
    if (!expect(TokenKind::RParen, CalcError::Syntax)) return kNoNode;
    const uint8_t call = makeNode(NodeKind::UserCall, position);
    if (call == kNoNode) return kNoNode;
    ast_.nodes[call].a = firstArg;
    ast_.nodes[call].nameOffset = nameOffset;
    ast_.nodes[call].nameLength = nameLength;
    return call;
  }

  uint8_t parseListLiteral(const int position) {
    advance();  // {
    const uint8_t list = makeNode(NodeKind::List, position);
    if (list == kNoNode) return kNoNode;
    if (current_.kind == TokenKind::RBrace) {
      advance();
      return list;
    }
    uint8_t first = kNoNode;
    uint8_t previous = kNoNode;
    for (;;) {
      const uint8_t elem = parseExpression(false);
      if (failed_) return kNoNode;
      if (first == kNoNode) {
        first = elem;
      } else {
        ast_.nodes[previous].next = elem;
      }
      previous = elem;
      if (current_.kind == TokenKind::Comma) {
        advance();
        continue;
      }
      break;
    }
    if (!expect(TokenKind::RBrace, CalcError::Syntax)) return kNoNode;
    ast_.nodes[list].a = first;
    return list;
  }

  uint8_t parseMatrixLiteral(const int position) {
    advance();  // [
    const uint8_t matrix = makeNode(NodeKind::Matrix, position);
    if (matrix == kNoNode) return kNoNode;
    if (current_.kind == TokenKind::RBracket) {
      fail(CalcError::Syntax, current_.position);
      return kNoNode;
    }
    uint8_t firstRow = kNoNode;
    uint8_t previousRow = kNoNode;
    for (;;) {
      const int rowPosition = current_.position;
      const uint8_t row = makeNode(NodeKind::List, rowPosition);
      if (row == kNoNode) return kNoNode;
      uint8_t firstElem = kNoNode;
      uint8_t previousElem = kNoNode;
      if (current_.kind == TokenKind::Semicolon || current_.kind == TokenKind::RBracket) {
        fail(CalcError::Syntax, current_.position);
        return kNoNode;
      }
      for (;;) {
        const uint8_t elem = parseExpression(false);
        if (failed_) return kNoNode;
        if (firstElem == kNoNode) {
          firstElem = elem;
        } else {
          ast_.nodes[previousElem].next = elem;
        }
        previousElem = elem;
        if (current_.kind == TokenKind::Comma) {
          advance();
          continue;
        }
        break;
      }
      ast_.nodes[row].a = firstElem;
      if (firstRow == kNoNode) {
        firstRow = row;
      } else {
        ast_.nodes[previousRow].next = row;
      }
      previousRow = row;
      if (current_.kind == TokenKind::Semicolon) {
        advance();
        continue;
      }
      break;
    }
    if (!expect(TokenKind::RBracket, CalcError::Syntax)) return kNoNode;
    ast_.nodes[matrix].a = firstRow;
    return matrix;
  }

  uint8_t parsePrimary() {
    const Token token = current_;
    if (token.kind == TokenKind::Number) {
      if (!std::isfinite(token.number)) {
        fail(CalcError::Overflow, token.position);
        return kNoNode;
      }
      const uint8_t node = makeNode(NodeKind::Number, token.position);
      if (node == kNoNode) return kNoNode;
      if (token.exact) {
        ast_.nodes[node].flags |= kNodeExact;
        ast_.nodes[node].data.rational = token.rational;
      } else {
        ast_.nodes[node].data.number = token.number;
      }
      advance();
      return node;
    }

    if (token.kind == TokenKind::Identifier) {
      if (token.name != nullptr && token.nameLength > 0) {
        ConstantId constant = ConstantId::Pi;
        if (findConstant(token.name, token.nameLength, constant)) {
          const uint8_t node = makeNode(NodeKind::Constant, token.position);
          if (node == kNoNode) return kNoNode;
          ast_.nodes[node].op = static_cast<uint8_t>(constant);
          advance();
          return node;
        }
        FunctionId function = FunctionId::Abs;
        if (findFunction(token.name, token.nameLength, function)) {
          advance();
          if (current_.kind == TokenKind::LParen) return parseCall(function, token.position);
          if (current_.kind == TokenKind::Equal || wordEquals(token.name, token.nameLength, "rate")) {
            const uint8_t node = makeNode(NodeKind::Variable, token.position);
            if (node == kNoNode) return kNoNode;
            const uint8_t offset = storeName(token.name, token.nameLength);
            if (failed_) return kNoNode;
            ast_.nodes[node].symbol = token.symbol;
            ast_.nodes[node].nameOffset = offset;
            ast_.nodes[node].nameLength = token.nameLength;
            return node;
          }
          fail(CalcError::Syntax, token.position);
          return kNoNode;
        }
        if (isKeywordName(token.name, token.nameLength)) {
          fail(CalcError::UnknownIdentifier, token.position);
          return kNoNode;
        }
        advance();
        if (current_.kind == TokenKind::LParen) {
          const uint8_t offset = storeName(token.name, token.nameLength);
          if (failed_) return kNoNode;
          return parseUserCall(offset, static_cast<uint8_t>(token.nameLength), token.position);
        }
        const uint8_t node = makeNode(NodeKind::Variable, token.position);
        if (node == kNoNode) return kNoNode;
        const uint8_t offset = storeName(token.name, token.nameLength);
        if (failed_) return kNoNode;
        ast_.nodes[node].symbol = token.symbol;
        ast_.nodes[node].nameOffset = offset;
        ast_.nodes[node].nameLength = token.nameLength;
        return node;
      }
      if (token.symbol != 0) {
        const uint8_t node = makeNode(NodeKind::Variable, token.position);
        if (node == kNoNode) return kNoNode;
        ast_.nodes[node].symbol = token.symbol;
        advance();
        return node;
      }
      fail(CalcError::UnknownIdentifier, token.position);
      return kNoNode;
    }

    if (token.kind == TokenKind::LParen) {
      advance();
      const uint8_t node = parseExpression(false);
      if (failed_) return kNoNode;
      if (!expect(TokenKind::RParen, CalcError::Syntax)) return kNoNode;
      return node;
    }

    if (token.kind == TokenKind::LBrace) return parseListLiteral(token.position);
    if (token.kind == TokenKind::LBracket) return parseMatrixLiteral(token.position);

    fail(CalcError::Syntax, token.position);
    return kNoNode;
  }
};

}  // namespace

const char* astName(const Ast& ast, const uint16_t offset, const uint8_t length) {
  if (length == 0 || static_cast<int>(offset) + static_cast<int>(length) > kMaxAstNameBytes) return nullptr;
  return ast.names + offset;
}

bool parseStatement(const char* text, const int length, Ast& ast, ParsedStatement& out) {
  if (text == nullptr || length <= 0) {
    out = ParsedStatement{};
    out.error = ErrorInfo{CalcError::Syntax, 0};
    return false;
  }
  Parser parser(text, length, ast);
  return parser.parse(out);
}

}  // namespace calc
