#include <gtest/gtest.h>

#include <cstring>

#include "CalcEditor.h"
#include "CalcKeys.h"
#include "CalcLayout.h"

namespace {

TEST(CalcEditor, InsertDeleteAndCursorMovement) {
  calc::Editor editor;
  editor.setColumns(10);
  EXPECT_TRUE(editor.insert("2+3"));
  EXPECT_EQ(editor.length(), 3);
  EXPECT_EQ(editor.cursor(), 3);
  EXPECT_TRUE(editor.insert("*4"));
  EXPECT_STREQ(editor.text(), "2+3*4");
  editor.moveLeft();
  editor.moveLeft();
  EXPECT_EQ(editor.cursor(), 3);
  EXPECT_TRUE(editor.backspace());
  EXPECT_STREQ(editor.text(), "2+*4");
  EXPECT_EQ(editor.cursor(), 2);
  editor.moveRight();
  EXPECT_EQ(editor.cursor(), 3);
  editor.moveCursorTo(0, 0);
  EXPECT_EQ(editor.cursor(), 0);
  editor.moveLeft();
  EXPECT_EQ(editor.cursor(), 0);
  editor.moveRight();
  EXPECT_EQ(editor.cursor(), 1);
  editor.clear();
  EXPECT_EQ(editor.length(), 0);
  EXPECT_EQ(editor.rowCount(), 1);
}

TEST(CalcEditor, Utf8CodepointsAreAtomic) {
  calc::Editor editor;
  editor.setColumns(10);
  // Greek alpha, beta, theta (two bytes each).
  EXPECT_TRUE(editor.setText("\xCE\xB1\xCE\xB2\xCE\xB8"));
  EXPECT_EQ(editor.length(), 6);
  EXPECT_EQ(editor.cursorRow(), 0);
  EXPECT_EQ(editor.cursorCol(), 3);
  editor.moveLeft();
  EXPECT_EQ(editor.cursorCol(), 2);
  EXPECT_TRUE(editor.backspace());
  EXPECT_STREQ(editor.text(), "\xCE\xB1\xCE\xB8");
  EXPECT_EQ(editor.cursorCol(), 1);
  editor.moveLeft();
  editor.moveRight();
  EXPECT_EQ(editor.cursorCol(), 1);
}

TEST(CalcEditor, SoftWrapAndVerticalMovement) {
  calc::Editor editor;
  editor.setColumns(4);
  EXPECT_TRUE(editor.setText("abcdefghij"));
  EXPECT_EQ(editor.rowCount(), 3);
  EXPECT_EQ(editor.rowStart(0), 0);
  EXPECT_EQ(editor.rowEnd(0), 4);
  EXPECT_EQ(editor.rowStart(1), 4);
  EXPECT_EQ(editor.rowEnd(1), 8);
  EXPECT_EQ(editor.rowStart(2), 8);
  EXPECT_EQ(editor.rowEnd(2), 10);
  EXPECT_EQ(editor.cursorRow(), 2);
  EXPECT_EQ(editor.cursorCol(), 2);

  editor.moveUp();
  EXPECT_EQ(editor.cursor(), 6);
  EXPECT_EQ(editor.cursorRow(), 1);
  EXPECT_EQ(editor.cursorCol(), 2);
  editor.moveUp();
  EXPECT_EQ(editor.cursor(), 2);
  EXPECT_EQ(editor.cursorRow(), 0);
  EXPECT_EQ(editor.cursorCol(), 2);
  editor.moveDown();
  EXPECT_EQ(editor.cursor(), 6);
  editor.moveDown();
  EXPECT_EQ(editor.cursor(), 10);
}

TEST(CalcEditor, ViewportFollowsCursor) {
  calc::Editor editor;
  editor.setColumns(4);
  EXPECT_TRUE(editor.setText("0123456789012345678901234567890123456789"));
  EXPECT_EQ(editor.rowCount(), 10);
  EXPECT_EQ(editor.viewportRow(), 6);
  editor.moveCursorTo(0, 0);
  EXPECT_EQ(editor.viewportRow(), 0);
  editor.moveCursorTo(7, 0);
  EXPECT_EQ(editor.viewportRow(), 4);
  editor.moveCursorTo(9, 0);
  EXPECT_EQ(editor.viewportRow(), 6);
}

TEST(CalcEditor, LimitAndSetText) {
  calc::Editor editor;
  editor.setColumns(20);
  char big[calc::kMaxExprBytes + 2];
  std::memset(big, '1', sizeof(big) - 1);
  big[sizeof(big) - 1] = '\0';
  EXPECT_FALSE(editor.setText(big));
  big[calc::kMaxExprBytes] = '\0';
  EXPECT_TRUE(editor.setText(big));
  EXPECT_EQ(editor.length(), calc::kMaxExprBytes);
  EXPECT_FALSE(editor.insert("2"));
}

TEST(CalcLayout, KeyGeometryIsInverseAndInsideKeypad) {
  const calc::CalcLayout layout = calc::makeLayout(480, 800);
  for (int pageIndex = 0; pageIndex < static_cast<int>(calc::CalcPage::Count); ++pageIndex) {
    const calc::CalcPage page = static_cast<calc::CalcPage>(pageIndex);
    const calc::KeyTab& tab = calc::keyTab(page);
    ASSERT_GE(tab.count, 1u);
    const calc::CalcRect& area = tab.count > 1 ? layout.keypadWithInner : layout.keypadNoInner;
    EXPECT_TRUE(calc::contains(area, area.x + area.w / 2, area.y + area.h / 2));
    for (int inner = 0; inner < static_cast<int>(tab.count); ++inner) {
      const calc::KeyGroup& def = tab.groups[inner];
      const int count = calc::keyCount(def);
      EXPECT_EQ(count, static_cast<int>(def.cols) * static_cast<int>(def.rows));
      for (int i = 0; i < count; ++i) {
        const calc::CalcRect rect = calc::keyRect(layout, page, inner, i);
        EXPECT_GE(rect.x, area.x);
        EXPECT_GE(rect.y, area.y);
        EXPECT_LE(rect.x + rect.w, area.x + area.w);
        EXPECT_LE(rect.y + rect.h, area.y + area.h);
        EXPECT_GE(rect.h, 44);
        const int cx = rect.x + rect.w / 2;
        const int cy = rect.y + rect.h / 2;
        EXPECT_EQ(calc::keyAt(layout, page, inner, cx, cy), i);
        EXPECT_EQ(calc::keyAt(layout, page, inner, rect.x, rect.y), i);
        EXPECT_EQ(calc::keyAt(layout, page, inner, rect.x + rect.w - 1, rect.y + rect.h - 1), i);
        EXPECT_EQ(calc::keyAt(layout, page, inner, rect.x - 1, rect.y - 1), -1);
      }
    }
  }
}

TEST(CalcLayout, InnerTabsAndEditorRowsFit) {
  const calc::CalcLayout layout = calc::makeLayout(480, 800);
  for (int pageIndex = 0; pageIndex < static_cast<int>(calc::CalcPage::Count); ++pageIndex) {
    const int count = calc::innerTabCount(static_cast<calc::CalcPage>(pageIndex));
    if (count <= 1) {
      EXPECT_EQ(calc::innerTabRect(layout, count, 0).w, 0);
      continue;
    }
    for (int i = 0; i < count; ++i) {
      const calc::CalcRect rect = calc::innerTabRect(layout, count, i);
      EXPECT_GE(rect.h, 44);
      EXPECT_GT(rect.w, 40);
      EXPECT_EQ(calc::innerTabAt(layout, count, rect.x + rect.w / 2, rect.y + rect.h / 2), i);
      EXPECT_EQ(calc::innerTabAt(layout, count, rect.x - 1, rect.y), -1);
    }
  }
  EXPECT_TRUE(calc::innerTabCount(calc::CalcPage::Trig) >= 2);
  EXPECT_TRUE(calc::innerTabCount(calc::CalcPage::Sym) >= 2);
  EXPECT_LE(calc::editorRowTop(layout, 3) + calc::editorRowHeight(), layout.editorBox.y + layout.editorBox.h);
  for (int i = 0; i < 4; ++i) {
    const calc::CalcRect arrow = calc::arrowRect(layout, i);
    EXPECT_GE(arrow.y + arrow.h, layout.editorBox.y);
    EXPECT_LE(arrow.y + arrow.h, layout.editorBox.y + layout.editorBox.h);
  }
}

TEST(CalcLayout, TabsArrowsAndGraphControls) {
  const calc::CalcLayout layout = calc::makeLayout(480, 800);
  for (int i = 0; i < 5; ++i) {
    const calc::CalcRect r = calc::tabRect(layout, i);
    EXPECT_EQ(calc::tabAt(layout, r.x + r.w / 2, r.y + r.h / 2), i);
    EXPECT_GE(r.h, 44);
  }
  for (int i = 0; i < 4; ++i) {
    const calc::CalcRect r = calc::arrowRect(layout, i);
    EXPECT_EQ(calc::arrowAt(layout, r.x + r.w / 2, r.y + r.h / 2), i);
    EXPECT_GE(r.h, 44);
  }
  for (int i = 0; i < 16; ++i) {
    const calc::CalcRect r = calc::graphControlRect(layout, i);
    EXPECT_EQ(calc::graphControlAt(layout, r.x + r.w / 2, r.y + r.h / 2), i);
    EXPECT_GE(r.h, 44);
  }
  EXPECT_EQ(calc::tabAt(layout, 470, 800), -1);
  EXPECT_EQ(calc::arrowAt(layout, 200, 100), -1);
}

TEST(CalcKeys, EveryInsertKeyHasText) {
  for (int pageIndex = 0; pageIndex < static_cast<int>(calc::CalcPage::Count); ++pageIndex) {
    const calc::KeyTab& tab = calc::keyTab(static_cast<calc::CalcPage>(pageIndex));
    ASSERT_GE(tab.count, 1u);
    for (int inner = 0; inner < static_cast<int>(tab.count); ++inner) {
      const calc::KeyGroup& page = tab.groups[inner];
      ASSERT_NE(page.label, nullptr);
      EXPECT_GT(std::strlen(page.label), 0u);
      const int count = calc::keyCount(page);
      for (int i = 0; i < count; ++i) {
        const calc::KeyDef& key = page.keys[i];
        ASSERT_NE(key.label, nullptr);
        EXPECT_GT(std::strlen(key.label), 0u);
        if (key.action == calc::KeyAction::InsertText) {
          ASSERT_NE(key.insert, nullptr);
          EXPECT_GT(std::strlen(key.insert), 0u);
        }
      }
    }
  }
}

}  // namespace
