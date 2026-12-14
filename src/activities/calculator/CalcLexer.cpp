#include "CalcLexer.h"

#include <cstdlib>
#include <cstring>

#include "CalcBuiltins.h"

namespace calc {
namespace {

bool isDigit(const char c) { return c >= '0' && c <= '9'; }

bool isAsciiLetter(const char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

bool isSpace(const char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

bool decodeUtf8(const char* text, const int length, const int pos, uint32_t& codepoint, int& bytes) {
  if (pos >= length) return false;
  const unsigned char first = static_cast<unsigned char>(text[pos]);
  if (first < 0x80) {
    codepoint = first;
    bytes = 1;
    return true;
  }
  if ((first & 0xE0) == 0xC0) {
    if (pos + 1 >= length) return false;
    const unsigned char second = static_cast<unsigned char>(text[pos + 1]);
    if ((second & 0xC0) != 0x80) return false;
    codepoint = ((first & 0x1F) << 6) | (second & 0x3F);
    bytes = 2;
    return true;
  }
  if ((first & 0xF0) == 0xE0) {
    if (pos + 2 >= length) return false;
    const unsigned char second = static_cast<unsigned char>(text[pos + 1]);
    const unsigned char third = static_cast<unsigned char>(text[pos + 2]);
    if ((second & 0xC0) != 0x80 || (third & 0xC0) != 0x80) return false;
    codepoint = ((first & 0x0F) << 12) | ((second & 0x3F) << 6) | (third & 0x3F);
    bytes = 3;
    return true;
  }
  return false;
}

bool isGreekLetter(const uint32_t cp) { return (cp >= 0x0391 && cp <= 0x03A9) || (cp >= 0x03B1 && cp <= 0x03C9); }

}  // namespace

Token Lexer::next() {
  while (pos_ < length_ && isSpace(text_[pos_])) ++pos_;
  Token token;
  token.position = pos_;
  if (pos_ >= length_) {
    token.kind = TokenKind::End;
    return token;
  }

  const char c = text_[pos_];

  // Number: digits, optional decimal point, optional scientific exponent.
  if (isDigit(c) || (c == '.' && pos_ + 1 < length_ && isDigit(text_[pos_ + 1]))) {
    const int start = pos_;
    int i = pos_;
    while (i < length_ && isDigit(text_[i])) ++i;
    if (i < length_ && text_[i] == '.') {
      ++i;
      while (i < length_ && isDigit(text_[i])) ++i;
    }
    if (i < length_ && (text_[i] == 'e' || text_[i] == 'E')) {
      int exp = i + 1;
      if (exp < length_ && (text_[exp] == '+' || text_[exp] == '-')) ++exp;
      if (exp < length_ && isDigit(text_[exp])) {
        while (exp < length_ && isDigit(text_[exp])) ++exp;
        i = exp;
      }
    }
    const int numberLength = i - start;
    if (numberLength >= 64) {
      pos_ = i;
      token.kind = TokenKind::Invalid;
      return token;
    }
    char buffer[64];
    std::memcpy(buffer, text_ + start, static_cast<size_t>(numberLength));
    buffer[numberLength] = '\0';
    char* end = nullptr;
    token.kind = TokenKind::Number;
    token.number = std::strtod(buffer, &end);
    token.position = start;
    pos_ = i;
    return token;
  }

  if (isAsciiLetter(c)) {
    int matched = 0;
    if (matchReservedIdentifier(text_ + pos_, length_ - pos_, matched)) {
      token.kind = TokenKind::Identifier;
      token.name = text_ + pos_;
      token.nameLength = static_cast<uint8_t>(matched);
      pos_ += matched;
      return token;
    }
    token.kind = TokenKind::Identifier;
    token.symbol = static_cast<uint32_t>(static_cast<unsigned char>(c));
    ++pos_;
    return token;
  }

  if (static_cast<unsigned char>(c) >= 0x80) {
    uint32_t cp = 0;
    int bytes = 0;
    const int start = pos_;
    if (!decodeUtf8(text_, length_, start, cp, bytes)) {
      token.kind = TokenKind::Invalid;
      ++pos_;
      return token;
    }
    pos_ += bytes;
    token.position = start;
    switch (cp) {
      case 0x00D7:  // ×
        token.kind = TokenKind::Star;
        return token;
      case 0x00F7:  // ÷
        token.kind = TokenKind::Slash;
        return token;
      case 0x2212:  // −
        token.kind = TokenKind::Minus;
        return token;
      case 0x2264:  // ≤
        token.kind = TokenKind::LessEqual;
        return token;
      case 0x2265:  // ≥
        token.kind = TokenKind::GreaterEqual;
        return token;
      case 0x2260:  // ≠
        token.kind = TokenKind::NotEqual;
        return token;
      case 0x03C0:  // π
        token.kind = TokenKind::Identifier;
        token.name = "pi";
        token.nameLength = 2;
        return token;
      case 0x03C4:  // τ
        token.kind = TokenKind::Identifier;
        token.name = "tau";
        token.nameLength = 3;
        return token;
      case 0x221E:  // ∞
        token.kind = TokenKind::Identifier;
        token.name = "inf";
        token.nameLength = 3;
        return token;
      default:
        if (isGreekLetter(cp)) {
          token.kind = TokenKind::Identifier;
          token.symbol = cp;
          return token;
        }
        token.kind = TokenKind::Invalid;
        return token;
    }
  }

  ++pos_;
  switch (c) {
    case '+':
      token.kind = TokenKind::Plus;
      break;
    case '-':
      token.kind = TokenKind::Minus;
      break;
    case '*':
      token.kind = TokenKind::Star;
      break;
    case '/':
      token.kind = TokenKind::Slash;
      break;
    case '^':
      token.kind = TokenKind::Caret;
      break;
    case '!':
      if (pos_ < length_ && text_[pos_] == '=') {
        ++pos_;
        token.kind = TokenKind::NotEqual;
      } else {
        token.kind = TokenKind::Bang;
      }
      break;
    case '%':
      token.kind = TokenKind::Percent;
      break;
    case '(':
      token.kind = TokenKind::LParen;
      break;
    case ')':
      token.kind = TokenKind::RParen;
      break;
    case ',':
      token.kind = TokenKind::Comma;
      break;
    case ';':
      token.kind = TokenKind::Semicolon;
      break;
    case '{':
      token.kind = TokenKind::LBrace;
      break;
    case '}':
      token.kind = TokenKind::RBrace;
      break;
    case '[':
      token.kind = TokenKind::LBracket;
      break;
    case ']':
      token.kind = TokenKind::RBracket;
      break;
    case '=':
      token.kind = TokenKind::Equal;
      break;
    case '<':
      if (pos_ < length_ && text_[pos_] == '=') {
        ++pos_;
        token.kind = TokenKind::LessEqual;
      } else {
        token.kind = TokenKind::Less;
      }
      break;
    case '>':
      if (pos_ < length_ && text_[pos_] == '=') {
        ++pos_;
        token.kind = TokenKind::GreaterEqual;
      } else {
        token.kind = TokenKind::Greater;
      }
      break;
    default:
      token.kind = TokenKind::Invalid;
      break;
  }
  return token;
}

}  // namespace calc
