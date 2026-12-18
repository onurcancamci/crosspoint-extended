#pragma once

#include <FreeInkUIDisplayTarget.h>
#include <crosspoint_apps/cp_app.h>
#include <crosspoint_apps/cp_app_support.h>

#include "CalcAlloc.h"
#include "CalcCanvas.h"
#include "CalcEditor.h"
#include "CalcEngine.h"
#include "CalcFonts.h"
#include "CalcGraph.h"
#include "CalcKeys.h"
#include "CalcLayout.h"
#include "CalcStorage.h"

// Scientific calculator, solver/CAS and grapher as a standalone SD-card app.
//
// The UI is the former built-in Calculator activity, now drawing into the app
// SDK framebuffer with the generated calc_* app BitmapFont cuts. State persists
// under /.crosspoint/apps/calculator/.
class CalculatorApp final {
 public:
  explicit CalculatorApp(freeink::ui::DisplayTarget& displayTarget);
  ~CalculatorApp() = default;

  int run();

 private:
  enum class Screen : uint8_t { Main = 0, Graph, GraphSettings, WindowEdit, History, Vars, Funcs, Help, Table };

  void initialize();
  void handleInput(const cpapp::InputState& input);
  void activateKey(const calc::KeyDef& key);
  void evaluateInput();
  void insertToken(const char* token);
  void showError(const calc::CalcError code);
  void addHistory(const char* expression, const char* result);
  void saveNow();

  void moveCursorByArrow(int arrow);
  void placeCursorAt(int x, int y);

  void handleMainTap(int x, int y);
  void openGraph();
  void handleGraphInput(const cpapp::InputState& input);
  void handleGraphSettingsInput(const cpapp::InputState& input);
  void renderGraphSettings();
  void openWindowEdit();
  void cancelWindowEdit();
  void applyWindowEdit();
  void handleHistoryInput(const cpapp::InputState& input);
  void handleVarsInput(const cpapp::InputState& input);
  void handleFuncsInput(const cpapp::InputState& input);
  void handleHelpInput(const cpapp::InputState& input);
  void handleTableInput(const cpapp::InputState& input);
  void openTable();
  void traceGraphAt(int x, int y);
  void analyzeCurrentGraph();
  bool handleBack();

  void renderHeader(const char* title, const char* right);
  void renderArrowStrip();
  void renderEditor();
  void renderResult();
  void renderTabs();
  void renderInnerTabs();
  void renderKeypad();
  void renderMain();
  void renderGraph();
  void renderHistory();
  void renderVars();
  void renderFuncs();
  void renderHelp();
  void renderTable();
  void render();
  calc::CalcRect historyRowRect(int visibleRow) const;
  calc::CalcRect varsRowRect(int visibleRow) const;
  calc::CalcRect funcsRowRect(int visibleRow) const;
  calc::CalcRect tableRowRect(int visibleRow) const;
  int historyVisibleRows() const;
  int varsVisibleRows() const;
  int tableVisibleRows() const;
  const char* currentAngleLabel() const;
  const char* keyLabel(const calc::KeyDef& key, char* buffer, size_t size) const;
  void requestUpdate() { updateRequested_ = true; }

  calc::CalcLayout layout_;
  calc::Editor editor_;
  calc::EvalContext context_;
  calc::Ast ast_;
  calc::Ast graphAst2_;
  calc::EngineResult engineResult_;
  calc::CalcConfig config_;
  calc::CalcArray<calc::HistoryEntry> historyStorage_;
  calc::HistoryEntry* history_ = nullptr;
  bool historyLoadFailed_ = false;
  int historyCount_ = 0;
  int historyScroll_ = 0;
  int varsScroll_ = 0;
  int funcsScroll_ = 0;
  int activeCurve_ = 0;
  int tableScroll_ = 0;
  int helpPage_ = 0;

  calc::CalcPage page_ = calc::CalcPage::Num;
  uint8_t innerIndex_ = 0;
  Screen screen_ = Screen::Main;
  char resultLine_[96] = {};
  char graphExpr_[calc::kMaxExprBytes + 1] = {};
  char graphStatus_[160] = {};
  char mainExprBackup_[calc::kMaxExprBytes + 1] = {};
  char mainResultBackup_[96] = {};
  uint8_t heldArrow_ = 0xFF;
  uint32_t lastRepeatMs_ = 0;
  calc::CalcCanvas canvas_;
  bool updateRequested_ = true;
};
