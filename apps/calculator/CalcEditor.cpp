#include "CalcEditor.h"

#include <cstring>

namespace calc {
namespace {

int utf8EncodeInternal(const uint32_t codepoint, char* out) {
  if (codepoint < 0x80) {
    out[0] = static_cast<char>(codepoint);
    return 1;
  }
  if (codepoint < 0x800) {
    out[0] = static_cast<char>(0xC0 | (codepoint >> 6));
    out[1] = static_cast<char>(0x80 | (codepoint & 0x3F));
    return 2;
  }
  if (codepoint < 0x10000) {
    out[0] = static_cast<char>(0xE0 | (codepoint >> 12));
    out[1] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
    out[2] = static_cast<char>(0x80 | (codepoint & 0x3F));
    return 3;
  }
  if (codepoint <= 0x10FFFF) {
    out[0] = static_cast<char>(0xF0 | (codepoint >> 18));
    out[1] = static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F));
    out[2] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
    out[3] = static_cast<char>(0x80 | (codepoint & 0x3F));
    return 4;
  }
  return 0;
}

}  // namespace

int utf8EncodeCodepoint(const uint32_t codepoint, char* out) { return utf8EncodeInternal(codepoint, out); }

int utf8CodepointBytes(const char* text, const int length, const int offset) {
  if (text == nullptr || offset < 0 || offset >= length) return 0;
  const unsigned char first = static_cast<unsigned char>(text[offset]);
  int expected = 1;
  if ((first & 0xE0) == 0xC0) {
    expected = 2;
  } else if ((first & 0xF0) == 0xE0) {
    expected = 3;
  } else if ((first & 0xF8) == 0xF0) {
    expected = 4;
  }
  for (int i = 1; i < expected; ++i) {
    if (offset + i >= length) return 1;
    const unsigned char next = static_cast<unsigned char>(text[offset + i]);
    if ((next & 0xC0) != 0x80) return 1;
  }
  return expected;
}

int utf8PreviousBoundary(const char* text, const int offset) {
  if (text == nullptr || offset <= 0) return 0;
  int pos = offset - 1;
  while (pos > 0 && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80) --pos;
  return pos;
}

int utf8CountCodepoints(const char* text, int start, int end) {
  if (start < 0) start = 0;
  if (end < start) return 0;
  int count = 0;
  int pos = start;
  while (pos < end) {
    const int bytes = utf8CodepointBytes(text, end, pos);
    if (bytes <= 0) break;
    pos += bytes;
    ++count;
  }
  return count;
}

int utf8OffsetByCodepoints(const char* text, const int start, const int end, int columns) {
  if (columns <= 0) return start;
  int pos = start;
  int count = 0;
  while (pos < end && count < columns) {
    const int bytes = utf8CodepointBytes(text, end, pos);
    if (bytes <= 0) break;
    pos += bytes;
    ++count;
  }
  return pos;
}

Editor::Editor() { clear(); }

void Editor::clear() {
  text_[0] = '\0';
  length_ = 0;
  cursor_ = 0;
  viewportRow_ = 0;
  relayout();
}

bool Editor::setText(const char* text, int length) {
  if (text == nullptr) return false;
  if (length < 0) length = static_cast<int>(std::strlen(text));
  if (length > kMaxExprBytes) return false;
  std::memcpy(text_, text, static_cast<size_t>(length));
  text_[length] = '\0';
  length_ = length;
  cursor_ = length;
  viewportRow_ = 0;
  relayout();
  return true;
}

void Editor::setColumns(int columns) {
  if (columns < 4) columns = 4;
  if (columns > 512) columns = 512;
  columns_ = columns;
  relayout();
}

void Editor::relayout() {
  rowCount_ = 0;
  int pos = 0;
  if (length_ == 0) {
    rowStart_[0] = 0;
    rowStart_[1] = 0;
    rowCount_ = 1;
  } else {
    while (pos < length_ && rowCount_ < kEditorMaxRows) {
      rowStart_[rowCount_] = static_cast<uint16_t>(pos);
      int col = 0;
      while (pos < length_ && col < columns_) {
        const int bytes = utf8CodepointBytes(text_, length_, pos);
        if (bytes <= 0) break;
        pos += bytes;
        ++col;
      }
      ++rowCount_;
    }
    if (rowCount_ >= kEditorMaxRows && pos < length_) {
      pos = length_;
    }
    rowStart_[rowCount_] = static_cast<uint16_t>(pos);
  }
  refreshCursor();
  ensureVisible();
}

void Editor::refreshCursor() {
  if (cursor_ < 0) cursor_ = 0;
  if (cursor_ > length_) cursor_ = length_;
  cursorRow_ = 0;
  for (int row = 0; row < rowCount_ - 1; ++row) {
    const int end = rowStart_[row + 1];
    if (cursor_ >= end) {
      cursorRow_ = row + 1;
    } else {
      break;
    }
  }
  const int start = rowStart_[cursorRow_];
  cursorCol_ = utf8CountCodepoints(text_, start, cursor_);
}

void Editor::ensureVisible() {
  if (cursorRow_ < viewportRow_) {
    viewportRow_ = cursorRow_;
  } else if (cursorRow_ >= viewportRow_ + kEditorVisibleRows) {
    viewportRow_ = cursorRow_ - kEditorVisibleRows + 1;
  }
  const int maxViewport = rowCount_ > kEditorVisibleRows ? rowCount_ - kEditorVisibleRows : 0;
  if (viewportRow_ > maxViewport) viewportRow_ = maxViewport;
  if (viewportRow_ < 0) viewportRow_ = 0;
}

void Editor::setCursorByte(const int byteOffset) {
  cursor_ = byteOffset;
  if (cursor_ < 0) cursor_ = 0;
  if (cursor_ > length_) cursor_ = length_;
  refreshCursor();
  ensureVisible();
}

int Editor::rowStart(const int row) const {
  if (row < 0) return 0;
  if (row >= rowCount_) return length_;
  return rowStart_[row];
}

int Editor::rowEnd(const int row) const {
  if (row < 0) return 0;
  if (row >= rowCount_) return length_;
  return rowStart_[row + 1];
}

bool Editor::insert(const char* text, int length) {
  if (text == nullptr) return false;
  if (length < 0) length = static_cast<int>(std::strlen(text));
  if (length <= 0 || length_ + length > kMaxExprBytes) return false;
  std::memmove(text_ + cursor_ + length, text_ + cursor_, static_cast<size_t>(length_ - cursor_ + 1));
  std::memcpy(text_ + cursor_, text, static_cast<size_t>(length));
  length_ += length;
  cursor_ += length;
  relayout();
  return true;
}

bool Editor::insertCodepoint(const uint32_t codepoint) {
  char out[4];
  const int length = utf8EncodeInternal(codepoint, out);
  if (length <= 0) return false;
  return insert(out, length);
}

bool Editor::backspace() {
  if (cursor_ <= 0) return false;
  const int previous = utf8PreviousBoundary(text_, cursor_);
  const int removed = cursor_ - previous;
  std::memmove(text_ + previous, text_ + cursor_, static_cast<size_t>(length_ - cursor_ + 1));
  length_ -= removed;
  cursor_ = previous;
  relayout();
  return true;
}

void Editor::moveLeft() {
  if (cursor_ <= 0) return;
  setCursorByte(utf8PreviousBoundary(text_, cursor_));
}

void Editor::moveRight() {
  if (cursor_ >= length_) return;
  const int bytes = utf8CodepointBytes(text_, length_, cursor_);
  if (bytes <= 0) return;
  setCursorByte(cursor_ + bytes);
}

void Editor::moveUp() {
  if (cursorRow_ <= 0) {
    setCursorByte(0);
    return;
  }
  const int targetRow = cursorRow_ - 1;
  const int start = rowStart(targetRow);
  const int end = rowEnd(targetRow);
  setCursorByte(utf8OffsetByCodepoints(text_, start, end, cursorCol_));
}

void Editor::moveDown() {
  if (cursorRow_ >= rowCount_ - 1) {
    setCursorByte(length_);
    return;
  }
  const int targetRow = cursorRow_ + 1;
  const int start = rowStart(targetRow);
  const int end = rowEnd(targetRow);
  setCursorByte(utf8OffsetByCodepoints(text_, start, end, cursorCol_));
}

void Editor::moveCursorTo(int row, int column) {
  if (row < 0) row = 0;
  if (row >= rowCount_) {
    setCursorByte(length_);
    return;
  }
  if (column < 0) column = 0;
  const int start = rowStart(row);
  const int end = rowEnd(row);
  setCursorByte(utf8OffsetByCodepoints(text_, start, end, column));
}

void Editor::moveCursorToEnd() {
  viewportRow_ = 0;
  setCursorByte(length_);
  ensureVisible();
}

}  // namespace calc
