#include "CalcParser.h"

#include <cmath>
#include <cstring>

#include "CalcLexer.h"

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

class Parser {
 public:
  Parser(const char* text, const int length, Ast& ast) : lexer_(text, length), ast_(ast) { advance(); }

  bool parse(ParsedStatement& out) {
    ast_.count = 0;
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
        out.assignSymbol = left.symbol;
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
      if (left.kind == NodeKind::Constant && left.op == static_cast<uint8_t>(ConstantId::Ans)) {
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

  uint8_t parseExpression(const bool allowRelation) {
    if (!enter()) return kNoNode;
    uint8_t node = parseAdditive();
    if (!failed_ && allowRelation && isRelationToken(current_.kind)) {
      const RelationOp op = relationOpFor(current_.kind);
      const int position = current_.position;
      advance();
      const uint8_t rhs = parseAdditive();
      if (!failed_) {
        const uint8_t index = makeNode(NodeKind::Relation, position);
        if (index != kNoNode) {
          ast_.nodes[index].op = static_cast<uint8_t>(op);
          ast_.nodes[index].a = node;
          ast_.nodes[index].b = rhs;
          node = index;
        }
      }
    }
    leave();
    return failed_ ? kNoNode : node;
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
    return current_.kind == TokenKind::Number || current_.kind == TokenKind::Identifier ||
           current_.kind == TokenKind::LParen;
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
    while (current_.kind == TokenKind::Bang || current_.kind == TokenKind::Percent) {
      const bool factorial = current_.kind == TokenKind::Bang;
      const int position = current_.position;
      advance();
      node = makeUnary(factorial ? UnaryOp::Factorial : UnaryOp::Percent, node, position);
      if (node == kNoNode) return kNoNode;
    }
    return node;
  }

  uint8_t parseCall(const FunctionId id, const int position) {
    if (current_.kind != TokenKind::LParen) {
      fail(CalcError::Syntax, current_.position);
      return kNoNode;
    }
    advance();
    uint8_t firstArg = kNoNode;
    uint8_t lastArg = kNoNode;
    int argc = 0;
    bool hadComma = false;
    bool semicolonMode = false;
    if (current_.kind != TokenKind::RParen) {
      const bool allowRelation = id == FunctionId::Solve;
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
        if (argc > 8) {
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
          if (id != FunctionId::Solve || hadComma) {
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
    }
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

  uint8_t parsePrimary() {
    const Token token = current_;
    if (token.kind == TokenKind::Number) {
      if (!std::isfinite(token.number)) {
        fail(CalcError::Overflow, token.position);
        return kNoNode;
      }
      const uint8_t node = makeNode(NodeKind::Number, token.position);
      if (node == kNoNode) return kNoNode;
      ast_.nodes[node].number = token.number;
      advance();
      return node;
    }

    if (token.kind == TokenKind::Identifier) {
      if (token.symbol != 0) {
        const uint8_t node = makeNode(NodeKind::Variable, token.position);
        if (node == kNoNode) return kNoNode;
        ast_.nodes[node].symbol = token.symbol;
        advance();
        return node;
      }
      if (token.name == nullptr || token.nameLength == 0) {
        fail(CalcError::UnknownIdentifier, token.position);
        return kNoNode;
      }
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
        return parseCall(function, token.position);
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

    fail(CalcError::Syntax, token.position);
    return kNoNode;
  }
};

}  // namespace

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
