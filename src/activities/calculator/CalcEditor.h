#pragma once

#include <cstdint>

namespace calc {

constexpr int kMaxExprBytes = 512;
constexpr int kEditorVisibleRows = 4;
constexpr int kEditorMaxRows = 128;

// utf8 helpers shared by the editor and layout tests.
int utf8CodepointBytes(const char* text, int length, int offset);
int utf8EncodeCodepoint(uint32_t codepoint, char* out);
int utf8PreviousBoundary(const char* text, int offset);
int utf8CountCodepoints(const char* text, int start, int end);
int utf8OffsetByCodepoints(const char* text, int start, int end, int columns);

class Editor {
 public:
  Editor();
  void clear();
  bool setText(const char* text, int length = -1);
  void setColumns(int columns);
  int columns() const { return columns_; }

  const char* text() const { return text_; }
  int length() const { return length_; }
  int cursor() const { return cursor_; }
  int cursorRow() const { return cursorRow_; }
  int cursorCol() const { return cursorCol_; }
  int rowCount() const { return rowCount_; }
  int viewportRow() const { return viewportRow_; }
  int rowStart(int row) const;
  int rowEnd(int row) const;

  bool insert(const char* text, int length = -1);
  bool insertCodepoint(uint32_t codepoint);
  bool backspace();
  void moveLeft();
  void moveRight();
  void moveUp();
  void moveDown();
  void moveCursorTo(int row, int column);
  void moveCursorToEnd();

 private:
  void relayout();
  void refreshCursor();
  void ensureVisible();
  void setCursorByte(int byteOffset);

  char text_[kMaxExprBytes + 1];
  int length_ = 0;
  int cursor_ = 0;
  int columns_ = 28;
  int rowCount_ = 1;
  int cursorRow_ = 0;
  int cursorCol_ = 0;
  int viewportRow_ = 0;
  uint16_t rowStart_[kEditorMaxRows + 1];
};

}  // namespace calc
