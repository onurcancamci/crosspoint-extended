#include <AppElf.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

bool xtensaToolchainAvailable() {
  const std::string probe =
      "command -v xtensa-esp32s3-elf-gcc >/dev/null 2>&1 || "
      "test -x \"$HOME/.platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32s3-elf-gcc\" || "
      "test -x /root/.platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32s3-elf-gcc";
  return std::system(probe.c_str()) == 0;
}

std::string readFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::ostringstream contents;
  contents << file.rdbuf();
  return contents.str();
}

std::string buildApp(const std::string& repoRoot, const std::string& app, const std::string& output,
                     const std::string& extraArgs = "") {
  const std::string command = "cd \"" + repoRoot + "\" && python3 scripts/build_app.py " + app + " --output \"" +
                              output + "\" " + extraArgs + " > /tmp/crosspoint_sdk_build.log 2>&1";
  EXPECT_EQ(std::system(command.c_str()), 0) << readFile("/tmp/crosspoint_sdk_build.log");
  return output;
}

bool allocExec(void*, uint32_t size, uint32_t, uint8_t** writePtr, uint32_t* execAddr) {
  *writePtr = static_cast<uint8_t*>(std::malloc(size != 0 ? size : 1));
  *execAddr = 0x40378000u;
  return *writePtr != nullptr;
}

bool allocData(void*, uint32_t size, uint32_t, uint8_t** addrPtr) {
  *addrPtr = static_cast<uint8_t*>(std::malloc(size != 0 ? size : 1));
  return *addrPtr != nullptr;
}

void freeExec(void*, uint8_t* ptr) { std::free(ptr); }
void freeData(void*, uint8_t* ptr) { std::free(ptr); }

// Builds against the pinned toolchain can emit hundreds of sections (one per
// C++ function/COMDAT and relocation group). Load each built app with the
// firmware's own ELF loader so release binaries cannot drift outside its
// metadata/section/relocation contract.
void expectLoads(const std::string& repoRoot, const std::string& appBytes, const char* expectedId) {
  std::ifstream manifest(repoRoot + "/scripts/app_exports.txt");
  ASSERT_TRUE(manifest.good());
  std::vector<std::string> names;
  std::string line;
  while (std::getline(manifest, line)) {
    const size_t comment = line.find('#');
    if (comment != std::string::npos) line.resize(comment);
    while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r')) line.pop_back();
    if (!line.empty()) names.push_back(line);
  }
  ASSERT_FALSE(names.empty());
  std::vector<appruntime::HostSymbol> symbols;
  for (size_t i = 0; i < names.size(); ++i) {
    symbols.push_back({names[i].c_str(), static_cast<uint32_t>(0x42001000u + i * 0x40u)});
  }
  const appruntime::HostSymbolTable hosts{symbols.data(), static_cast<uint32_t>(symbols.size()),
                                          appruntime::kHostAbiVersion};
  const appruntime::AppMemory memory{nullptr, &allocExec, &allocData, &freeExec, &freeData};
  appruntime::LoadedApp app{};
  appruntime::AppErrorInfo error{};
  const auto* bytes = reinterpret_cast<const uint8_t*>(appBytes.data());
  ASSERT_TRUE(appruntime::loadApp(bytes, appBytes.size(), hosts, memory, app, error))
      << appruntime::errorName(error.error) << ": " << error.detail;
  EXPECT_EQ(std::string(app.metadata.id), expectedId);
  appruntime::unloadApp(app, memory);
}

}  // namespace

TEST(AppSdkBuild, TallyAndSmokeBuildAsValidSelectiveEtRel) {
  if (!xtensaToolchainAvailable()) GTEST_SKIP() << "Xtensa toolchain not installed";
  const std::string root = CROSSPOINT_REPO_ROOT;
  const std::string tallyOut = "/tmp/crosspoint_sdk_tally.bin";
  const std::string smokeOut = "/tmp/crosspoint_sdk_smoke.bin";

  buildApp(root, "examples/apps/tally", tallyOut);
  const std::string tallyBytes = readFile(tallyOut);
  ASSERT_GT(tallyBytes.size(), 64u);
  EXPECT_EQ(tallyBytes.compare(0, 4,
                               "\x7f"
                               "ELF"),
            0);
  expectLoads(root, tallyBytes, "tally");

  buildApp(root, "examples/apps/smoke", smokeOut);
  const std::string smokeBytes = readFile(smokeOut);
  ASSERT_GT(smokeBytes.size(), 64u);
  EXPECT_EQ(smokeBytes.compare(0, 4,
                               "\x7f"
                               "ELF"),
            0);
  expectLoads(root, smokeBytes, "smoke");

  const std::string report = readFile(smokeOut + ".sdk.json");
  EXPECT_NE(report.find("\"sdk/framework/src/status_panel.cpp\""), std::string::npos) << report;
  EXPECT_NE(report.find("\"freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp\""), std::string::npos) << report;
  EXPECT_NE(report.find("\"small\""), std::string::npos) << report;
  EXPECT_EQ(report.find("unused_panel"), std::string::npos) << report;
  EXPECT_EQ(report.find("font.large"), std::string::npos) << report;
  EXPECT_EQ(report.find("cut_large"), std::string::npos) << report;

  // The ELF must contain the referenced framework symbol, FreeInkUI source and
  // small font cut, and none of the unreferenced component/cut symbols.
  EXPECT_NE(smokeBytes.find("cp_sdk_draw_status_header"), std::string::npos);
  EXPECT_NE(smokeBytes.find("cp_sdk_font_cut_small"), std::string::npos);
  EXPECT_NE(smokeBytes.find("defaultThemeTokens"), std::string::npos);
  EXPECT_EQ(smokeBytes.find("cp_sdk_draw_unused_panel"), std::string::npos);
  EXPECT_EQ(smokeBytes.find("cp_sdk_font_cut_large"), std::string::npos);
}

TEST(AppSdkBuild, ToyboxSampleLinksOnlyUsedFrameworkAndFontCuts) {
  if (!xtensaToolchainAvailable()) GTEST_SKIP() << "Xtensa toolchain not installed";
  const std::string root = CROSSPOINT_REPO_ROOT;
  const std::string out = "/tmp/crosspoint_sdk_toybox.bin";
  buildApp(root, "examples/apps/toybox", out);
  const std::string bytes = readFile(out);
  ASSERT_GT(bytes.size(), 64u);
  EXPECT_EQ(bytes.compare(0, 4,
                          "\x7f"
                          "ELF"),
            0);
  expectLoads(root, bytes, "toybox");

  const std::string report = readFile(out + ".sdk.json");
  EXPECT_NE(report.find("sdk/framework/toybox/ToyboxFonts.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/ToyboxSeed.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_20.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_30.cpp"), std::string::npos) << report;
  ASSERT_NE(report.find("\"font_cuts\""), std::string::npos) << report;
  EXPECT_EQ(report.find("calc_"), std::string::npos) << report;
  EXPECT_EQ(report.find("toybox_10"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxKeyboard"), std::string::npos) << report;
  EXPECT_EQ(report.find("unused_panel"), std::string::npos) << report;
  EXPECT_EQ(report.find("status_panel"), std::string::npos) << report;

  // The ELF carries the selected Toybox components/cuts only: no calculator,
  // Instrument or reading cuts, no unused Toybox cut, no keyboard or fixture
  // component symbols.
  EXPECT_NE(bytes.find("cp_sdk_font_toybox_20"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_toybox_30"), std::string::npos);
  EXPECT_NE(bytes.find("_ZN6toybox4seedEv"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_toybox_10"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_calc_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_instrument_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_reading_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_draw_unused_panel"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_draw_status_header"), std::string::npos);
  EXPECT_EQ(bytes.find("drawSearchKeyboard"), std::string::npos);
}

TEST(AppSdkBuild, ChessAppLinksOnlyUsedFrameworkAndFontCuts) {
  if (!xtensaToolchainAvailable()) GTEST_SKIP() << "Xtensa toolchain not installed";
  const std::string root = CROSSPOINT_REPO_ROOT;
  const std::string out = "/tmp/crosspoint_sdk_chess.bin";
  buildApp(root, "apps/chess", out);
  const std::string bytes = readFile(out);
  ASSERT_GT(bytes.size(), 64u);
  ASSERT_LT(bytes.size(), 4u * 1024u * 1024u);
  EXPECT_EQ(bytes.compare(0, 4,
                          "\x7f"
                          "ELF"),
            0);
  expectLoads(root, bytes, "chess");

  const std::string report = readFile(out + ".sdk.json");
  EXPECT_NE(report.find("sdk/framework/toybox/ToyboxFonts.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_10.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_20.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_30.cpp"), std::string::npos) << report;
  EXPECT_EQ(report.find("calc_"), std::string::npos) << report;
  EXPECT_EQ(report.find("instrument_"), std::string::npos) << report;
  EXPECT_EQ(report.find("reading_"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxKeyboard"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxSeed"), std::string::npos) << report;
  EXPECT_EQ(report.find("unused_panel"), std::string::npos) << report;
  EXPECT_EQ(report.find("status_panel"), std::string::npos) << report;

  EXPECT_NE(bytes.find("cp_sdk_font_toybox_10"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_toybox_20"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_toybox_30"), std::string::npos);
  EXPECT_NE(bytes.find("_ZN6toybox16verifyCutMetricsE"), std::string::npos);
  EXPECT_NE(bytes.find("chess.sav"), std::string::npos);
  EXPECT_NE(bytes.find("chess.cfg"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_calc_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_instrument_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_reading_"), std::string::npos);
  EXPECT_EQ(bytes.find("_ZN6toybox4seedEv"), std::string::npos);
  EXPECT_EQ(bytes.find("drawSearchKeyboard"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_draw_unused_panel"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_draw_status_header"), std::string::npos);
}

TEST(AppSdkBuild, CalculatorAppBuildsSelectivelyWithCalcFontsOnly) {
  if (!xtensaToolchainAvailable()) GTEST_SKIP() << "Xtensa toolchain not installed";
  const std::string root = CROSSPOINT_REPO_ROOT;
  const std::string out = "/tmp/crosspoint_sdk_calculator.bin";
  buildApp(root, "apps/calculator", out);
  const std::string bytes = readFile(out);
  ASSERT_GT(bytes.size(), 64u);
  ASSERT_LT(bytes.size(), 4u * 1024u * 1024u);
  EXPECT_EQ(bytes.compare(0, 4,
                          "\x7f"
                          "ELF"),
            0);
  expectLoads(root, bytes, "calculator");

  const std::string report = readFile(out + ".sdk.json");
  EXPECT_NE(report.find("freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("\"font_cuts\""), std::string::npos) << report;
  for (const char* cut : {"calc_6_regular", "calc_8_regular", "calc_8_bold", "calc_10_regular", "calc_10_bold"}) {
    EXPECT_NE(report.find(std::string("\"") + cut + "\""), std::string::npos) << report;
  }
  EXPECT_EQ(report.find("toybox_"), std::string::npos) << report;
  EXPECT_EQ(report.find("instrument_"), std::string::npos) << report;
  EXPECT_EQ(report.find("reading_serif"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxFonts"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxKeyboard"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxSeed"), std::string::npos) << report;
  EXPECT_EQ(report.find("unused_panel"), std::string::npos) << report;
  EXPECT_EQ(report.find("status_panel"), std::string::npos) << report;

  EXPECT_NE(bytes.find("cp_sdk_font_calc_6_regular"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_calc_8_regular"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_calc_8_bold"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_calc_10_regular"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_calc_10_bold"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_toybox_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_instrument_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_reading_"), std::string::npos);
  EXPECT_NE(bytes.find("cp_app_entry"), std::string::npos);
  EXPECT_NE(bytes.find("calculator\0"), std::string::npos);
  EXPECT_NE(bytes.find("/.crosspoint/apps/calculator/calc.cfg"), std::string::npos);
  EXPECT_NE(bytes.find("/.crosspoint/apps/calculator/calc.hist"), std::string::npos);
  EXPECT_NE(bytes.find("/.crosspoint/apps/calculator/calc.vars"), std::string::npos);
  EXPECT_EQ(bytes.find("/.crosspoint/calc.cfg"), std::string::npos);
  EXPECT_NE(report.find("cp_storage_mkdir"), std::string::npos) << report;
  EXPECT_NE(report.find("cp_storage_open_path"), std::string::npos) << report;
  EXPECT_NE(report.find("cp_input_swallow_touch"), std::string::npos) << report;
}

TEST(AppSdkBuild, PokerAppLinksOnlyUsedFrameworkAndFontCuts) {
  if (!xtensaToolchainAvailable()) GTEST_SKIP() << "Xtensa toolchain not installed";
  const std::string root = CROSSPOINT_REPO_ROOT;
  const std::string out = "/tmp/crosspoint_sdk_poker.bin";
  buildApp(root, "apps/poker", out);
  const std::string bytes = readFile(out);
  ASSERT_GT(bytes.size(), 64u);
  ASSERT_LT(bytes.size(), 4u * 1024u * 1024u);
  EXPECT_EQ(bytes.compare(0, 4,
                          "\x7f"
                          "ELF"),
            0);
  expectLoads(root, bytes, "poker");

  const std::string report = readFile(out + ".sdk.json");
  EXPECT_NE(report.find("sdk/framework/toybox/ToyboxFonts.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_10.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_20.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_30.cpp"), std::string::npos) << report;
  EXPECT_EQ(report.find("calc_"), std::string::npos) << report;
  EXPECT_EQ(report.find("instrument_"), std::string::npos) << report;
  EXPECT_EQ(report.find("reading_"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxKeyboard"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxSeed"), std::string::npos) << report;
  EXPECT_EQ(report.find("unused_panel"), std::string::npos) << report;
  EXPECT_EQ(report.find("status_panel"), std::string::npos) << report;

  EXPECT_NE(bytes.find("cp_sdk_font_toybox_10"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_toybox_20"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_toybox_30"), std::string::npos);
  EXPECT_NE(bytes.find("_ZN6toybox16verifyCutMetricsE"), std::string::npos);
  EXPECT_NE(bytes.find("cp_app_entry"), std::string::npos);
  EXPECT_NE(bytes.find("/.crosspoint/apps/poker/poker.sav"), std::string::npos);
  EXPECT_NE(bytes.find("/.crosspoint/apps/poker/poker.cfg"), std::string::npos);
  EXPECT_NE(bytes.find("/.crosspoint/apps/poker"), std::string::npos);
  EXPECT_EQ(bytes.find("/.crosspoint/poker."), std::string::npos);
  EXPECT_NE(report.find("cp_storage_mkdir"), std::string::npos) << report;
  EXPECT_NE(report.find("cp_storage_open_path"), std::string::npos) << report;
  EXPECT_EQ(bytes.find("cp_sdk_font_calc_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_instrument_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_reading_"), std::string::npos);
  EXPECT_EQ(bytes.find("_ZN6toybox4seedEv"), std::string::npos);
  EXPECT_EQ(bytes.find("drawSearchKeyboard"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_draw_unused_panel"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_draw_status_header"), std::string::npos);
}

TEST(AppSdkBuild, ReadingStatsAppLinksOnlyUsedFrameworkAndFontCuts) {
  if (!xtensaToolchainAvailable()) GTEST_SKIP() << "Xtensa toolchain not installed";
  const std::string root = CROSSPOINT_REPO_ROOT;
  const std::string out = "/tmp/crosspoint_sdk_reading_stats.bin";
  buildApp(root, "apps/reading-stats", out);
  const std::string bytes = readFile(out);
  ASSERT_GT(bytes.size(), 64u);
  ASSERT_LT(bytes.size(), 4u * 1024u * 1024u);
  EXPECT_EQ(bytes.compare(0, 4,
                          "\x7f"
                          "ELF"),
            0);
  expectLoads(root, bytes, "reading-stats");

  const std::string report = readFile(out + ".sdk.json");
  EXPECT_NE(report.find("sdk/framework/toybox/ToyboxFonts.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_10.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_20.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_30.cpp"), std::string::npos) << report;
  EXPECT_EQ(report.find("calc_"), std::string::npos) << report;
  EXPECT_EQ(report.find("instrument_"), std::string::npos) << report;
  EXPECT_EQ(report.find("reading_serif"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxKeyboard"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxSeed"), std::string::npos) << report;
  EXPECT_EQ(report.find("unused_panel"), std::string::npos) << report;
  EXPECT_EQ(report.find("status_panel"), std::string::npos) << report;

  EXPECT_NE(bytes.find("cp_sdk_font_toybox_10"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_toybox_20"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_toybox_30"), std::string::npos);
  EXPECT_NE(bytes.find("cp_app_entry"), std::string::npos);
  EXPECT_NE(bytes.find("/.crosspoint/reading_sessions.jsonl"), std::string::npos);
  EXPECT_NE(report.find("cp_storage_open_path"), std::string::npos) << report;
  EXPECT_NE(report.find("cp_storage_close"), std::string::npos) << report;
  EXPECT_NE(report.find("cp_malloc_psram"), std::string::npos) << report;
  EXPECT_NE(report.find("cp_free"), std::string::npos) << report;
  EXPECT_EQ(report.find("cp_storage_write"), std::string::npos) << report;
  EXPECT_EQ(report.find("cp_storage_open\""), std::string::npos) << report;
  EXPECT_EQ(bytes.find("cp_sdk_font_calc_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_instrument_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_reading_"), std::string::npos);
  EXPECT_EQ(bytes.find("_ZN6toybox4seedEv"), std::string::npos);
  EXPECT_EQ(bytes.find("drawSearchKeyboard"), std::string::npos);
}

TEST(AppSdkBuild, SudokuAppLinksOnlyUsedFrameworkAndFontCuts) {
  if (!xtensaToolchainAvailable()) GTEST_SKIP() << "Xtensa toolchain not installed";
  const std::string root = CROSSPOINT_REPO_ROOT;
  const std::string out = "/tmp/crosspoint_sdk_sudoku.bin";
  buildApp(root, "apps/sudoku", out);
  const std::string bytes = readFile(out);
  ASSERT_GT(bytes.size(), 64u);
  ASSERT_LT(bytes.size(), 4u * 1024u * 1024u);
  EXPECT_EQ(bytes.compare(0, 4,
                          "\x7f"
                          "ELF"),
            0);
  expectLoads(root, bytes, "sudoku");

  const std::string report = readFile(out + ".sdk.json");
  EXPECT_NE(report.find("sdk/framework/toybox/ToyboxFonts.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_10.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_20.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_30.cpp"), std::string::npos) << report;
  EXPECT_EQ(report.find("calc_"), std::string::npos) << report;
  EXPECT_EQ(report.find("instrument_"), std::string::npos) << report;
  EXPECT_EQ(report.find("reading_"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxKeyboard"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxSeed"), std::string::npos) << report;
  EXPECT_EQ(report.find("unused_panel"), std::string::npos) << report;
  EXPECT_EQ(report.find("status_panel"), std::string::npos) << report;

  EXPECT_NE(bytes.find("cp_sdk_font_toybox_10"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_toybox_20"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_toybox_30"), std::string::npos);
  EXPECT_NE(bytes.find("_ZN6toybox16verifyCutMetricsE"), std::string::npos);
  EXPECT_NE(bytes.find("cp_app_entry"), std::string::npos);
  EXPECT_NE(bytes.find("/.crosspoint/apps/sudoku/sudoku.sav"), std::string::npos);
  EXPECT_NE(bytes.find("/.crosspoint/apps/sudoku"), std::string::npos);
  EXPECT_EQ(bytes.find("/.crosspoint/sudoku.sav"), std::string::npos);
  EXPECT_NE(report.find("cp_storage_mkdir"), std::string::npos) << report;
  EXPECT_NE(report.find("cp_storage_open_path"), std::string::npos) << report;
  EXPECT_NE(report.find("cp_input_swallow_touch"), std::string::npos) << report;
  EXPECT_EQ(bytes.find("cp_sdk_font_calc_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_instrument_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_reading_"), std::string::npos);
  EXPECT_EQ(bytes.find("_ZN6toybox4seedEv"), std::string::npos);
  EXPECT_EQ(bytes.find("drawSearchKeyboard"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_draw_unused_panel"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_draw_status_header"), std::string::npos);
}

TEST(AppSdkBuild, BackgammonAppLinksOnlyUsedFrameworkAndFontCuts) {
  if (!xtensaToolchainAvailable()) GTEST_SKIP() << "Xtensa toolchain not installed";
  const std::string root = CROSSPOINT_REPO_ROOT;
  const std::string out = "/tmp/crosspoint_sdk_backgammon.bin";
  buildApp(root, "apps/backgammon", out);
  const std::string bytes = readFile(out);
  ASSERT_GT(bytes.size(), 64u);
  ASSERT_LT(bytes.size(), 4u * 1024u * 1024u);
  EXPECT_EQ(bytes.compare(0, 4,
                          "\x7f"
                          "ELF"),
            0);
  expectLoads(root, bytes, "backgammon");

  const std::string report = readFile(out + ".sdk.json");
  EXPECT_NE(report.find("sdk/framework/toybox/ToyboxFonts.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_10.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_20.cpp"), std::string::npos) << report;
  EXPECT_NE(report.find("sdk/framework/toybox/fonts/toybox_30.cpp"), std::string::npos) << report;
  EXPECT_EQ(report.find("calc_"), std::string::npos) << report;
  EXPECT_EQ(report.find("instrument_"), std::string::npos) << report;
  EXPECT_EQ(report.find("reading_"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxKeyboard"), std::string::npos) << report;
  EXPECT_EQ(report.find("ToyboxSeed"), std::string::npos) << report;
  EXPECT_EQ(report.find("unused_panel"), std::string::npos) << report;
  EXPECT_EQ(report.find("status_panel"), std::string::npos) << report;

  EXPECT_NE(bytes.find("cp_sdk_font_toybox_10"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_toybox_20"), std::string::npos);
  EXPECT_NE(bytes.find("cp_sdk_font_toybox_30"), std::string::npos);
  EXPECT_NE(bytes.find("_ZN6toybox16verifyCutMetricsE"), std::string::npos);
  EXPECT_NE(bytes.find("backgammon.sav"), std::string::npos);
  EXPECT_NE(bytes.find("backgammon.cfg"), std::string::npos);
  EXPECT_NE(bytes.find("/.crosspoint/apps/backgammon"), std::string::npos);
  EXPECT_EQ(bytes.find("/.crosspoint/backgammon.sav"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_calc_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_instrument_"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_font_reading_"), std::string::npos);
  EXPECT_EQ(bytes.find("_ZN6toybox4seedEv"), std::string::npos);
  EXPECT_EQ(bytes.find("drawSearchKeyboard"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_draw_unused_panel"), std::string::npos);
  EXPECT_EQ(bytes.find("cp_sdk_draw_status_header"), std::string::npos);
}

TEST(AppSdkBuild, RejectsPrivateFirmwareSymbolReferences) {
  if (!xtensaToolchainAvailable()) GTEST_SKIP() << "Xtensa toolchain not installed";
  const std::string root = CROSSPOINT_REPO_ROOT;
  const std::string appDir = "/tmp/crosspoint_sdk_bad_app";
  const std::string output = "/tmp/crosspoint_sdk_bad.bin";
  ASSERT_EQ(std::system(("rm -rf \"" + appDir + "\" && mkdir -p \"" + appDir + "\"").c_str()), 0);
  {
    std::ofstream source(appDir + "/bad.c");
    source << "#include <crosspoint_apps/cp_app.h>\n"
              "CP_APP_METADATA(\"bad\", \"Bad\", 1, CP_HOST_ABI_VERSION);\n"
              "extern int firmware_private_symbol(void);\n"
              "int cp_app_entry(void) { return firmware_private_symbol(); }\n";
  }
  const std::string command = "cd \"" + root + "\" && python3 scripts/build_app.py \"" + appDir + "\" --output \"" +
                              output + "\" > /tmp/crosspoint_sdk_bad.log 2>&1";
  ASSERT_NE(std::system(command.c_str()), 0);
  const std::string log = readFile("/tmp/crosspoint_sdk_bad.log");
  EXPECT_NE(log.find("firmware_private_symbol"), std::string::npos) << log;
  EXPECT_NE(log.find("app_exports.txt"), std::string::npos) << log;
}

TEST(AppSdkBuild, AcceptsExternalSdkIncludeAndSourceRoots) {
  if (!xtensaToolchainAvailable()) GTEST_SKIP() << "Xtensa toolchain not installed";
  const std::string root = CROSSPOINT_REPO_ROOT;
  const std::string sdkRoot = "/tmp/crosspoint_sdk_ext_root";
  const std::string appDir = "/tmp/crosspoint_sdk_ext_app";
  const std::string output = "/tmp/crosspoint_sdk_ext.bin";
  ASSERT_EQ(std::system(("rm -rf \"" + sdkRoot + "\" \"" + appDir + "\" && mkdir -p \"" + sdkRoot + "/include\" \"" +
                         sdkRoot + "/src\" \"" + appDir + "\"")
                            .c_str()),
            0);
  {
    std::ofstream header(sdkRoot + "/include/ext_sdk.h");
    header << "#pragma once\nextern \"C\" int ext_component_value(void);\n";
    std::ofstream component(sdkRoot + "/src/ext_component.cpp");
    component << "#include <ext_sdk.h>\nextern \"C\" int ext_component_value(void) { return 17; }\n";
    std::ofstream manifest(sdkRoot + "/sdk_sources.json");
    manifest << "{\"components\":[{\"name\":\"ext.component\",\"kind\":\"framework\","
                "\"source\":\"src/ext_component.cpp\",\"provides\":[\"ext_component_value\"]}]}\n";
    std::ofstream app(appDir + "/app.cpp");
    app << "#include <crosspoint_apps/cp_app.h>\n"
           "#include <ext_sdk.h>\n"
           "CP_APP_METADATA(\"ext\", \"Ext\", 1, CP_HOST_ABI_VERSION);\n"
           "int cp_app_entry(void) { return ext_component_value() == 17 ? 0 : 1; }\n";
  }
  buildApp(root, "\"" + appDir + "\"", output,
           "--sdk-include \"" + sdkRoot + "/include\" --sdk-source \"" + sdkRoot + "\"");
  const std::string report = readFile(output + ".sdk.json");
  EXPECT_NE(report.find("\"ext.component\""), std::string::npos) << report;
  EXPECT_NE(report.find("ext_component.cpp"), std::string::npos) << report;
}
