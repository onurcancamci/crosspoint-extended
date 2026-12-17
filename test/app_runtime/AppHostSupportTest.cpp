#include <AppHostSupport.h>
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>

namespace {

using appruntime::commitStorageWrite;
using appruntime::copyInputSnapshot;
using appruntime::deleteStoragePath;
using appruntime::makeStorageParentPath;
using appruntime::makeStorageTempPath;
using appruntime::mkdirStoragePath;
using appruntime::prepareStorageWritePath;
using appruntime::StoragePathOps;
using appruntime::validAbsoluteStoragePath;

TEST(AppHostSupport, AbiV2HeaderAndInputSnapshotLayout) {
  EXPECT_EQ(CP_HOST_ABI_VERSION, 2u);
  EXPECT_EQ(offsetof(cp_input_snapshot_t, struct_size), 0u);
  EXPECT_EQ(offsetof(cp_input_snapshot_t, pressed), 4u);
  EXPECT_EQ(offsetof(cp_input_snapshot_t, released), 8u);
  EXPECT_EQ(offsetof(cp_input_snapshot_t, held), 12u);
  EXPECT_EQ(offsetof(cp_input_snapshot_t, touch_x), 16u);
  EXPECT_EQ(offsetof(cp_input_snapshot_t, touch_y), 20u);
  EXPECT_EQ(offsetof(cp_input_snapshot_t, touch_flags), 24u);
  EXPECT_EQ(offsetof(cp_input_snapshot_t, reserved), 28u);
  EXPECT_EQ(offsetof(cp_input_snapshot_t, touch_held), 32u);
  EXPECT_EQ(offsetof(cp_input_snapshot_t, swipe_dir), 36u);
  EXPECT_EQ(offsetof(cp_input_snapshot_t, swipe_start_x), 40u);
  EXPECT_EQ(offsetof(cp_input_snapshot_t, swipe_start_y), 44u);
}

TEST(AppHostSupport, CopiesInputSnapshotRespectingStructSize) {
  cp_input_snapshot_t source{};
  source.struct_size = sizeof(source);
  source.pressed = 0x11u;
  source.released = 0x22u;
  source.held = 0x33u;
  source.touch_x = 120;
  source.touch_y = 240;
  source.touch_flags = CP_TOUCH_DOWN;
  source.reserved = 0x44u;
  source.touch_held = 1u;
  source.swipe_dir = CP_SWIPE_LEFT;
  source.swipe_start_x = 300;
  source.swipe_start_y = 400;

  cp_input_snapshot_t legacy{};
  std::memset(&legacy, 0xA5, sizeof(legacy));
  legacy.struct_size = 32u;
  copyInputSnapshot(source, &legacy);
  EXPECT_EQ(legacy.struct_size, 32u);
  EXPECT_EQ(legacy.pressed, 0x11u);
  EXPECT_EQ(legacy.released, 0x22u);
  EXPECT_EQ(legacy.held, 0x33u);
  EXPECT_EQ(legacy.touch_x, 120);
  EXPECT_EQ(legacy.touch_y, 240);
  EXPECT_EQ(legacy.touch_flags, CP_TOUCH_DOWN);
  EXPECT_EQ(legacy.reserved, 0x44u);
  EXPECT_EQ(legacy.touch_held, 0xA5A5A5A5u);
  EXPECT_EQ(legacy.swipe_dir, 0xA5A5A5A5u);
  EXPECT_EQ(legacy.swipe_start_x, static_cast<int32_t>(0xA5A5A5A5u));
  EXPECT_EQ(legacy.swipe_start_y, static_cast<int32_t>(0xA5A5A5A5u));

  cp_input_snapshot_t current{};
  std::memset(&current, 0xA5, sizeof(current));
  current.struct_size = sizeof(current);
  copyInputSnapshot(source, &current);
  EXPECT_EQ(current.struct_size, sizeof(current));
  EXPECT_EQ(current.touch_held, 1u);
  EXPECT_EQ(current.swipe_dir, CP_SWIPE_LEFT);
  EXPECT_EQ(current.swipe_start_x, 300);
  EXPECT_EQ(current.swipe_start_y, 400);

  cp_input_snapshot_t oversized{};
  std::memset(&oversized, 0xA5, sizeof(oversized));
  oversized.struct_size = sizeof(oversized) + 16u;
  copyInputSnapshot(source, &oversized);
  EXPECT_EQ(oversized.struct_size, sizeof(source));
  EXPECT_EQ(oversized.swipe_start_y, 400);
}

TEST(AppHostSupport, ValidatesAbsoluteStoragePaths) {
  EXPECT_TRUE(validAbsoluteStoragePath("/a"));
  EXPECT_TRUE(validAbsoluteStoragePath("/.crosspoint/apps/tally/state"));
  EXPECT_TRUE(validAbsoluteStoragePath("/Books/My Book.txt"));
  EXPECT_TRUE(validAbsoluteStoragePath("/a-b_c.d/e"));

  EXPECT_FALSE(validAbsoluteStoragePath(nullptr));
  EXPECT_FALSE(validAbsoluteStoragePath(""));
  EXPECT_FALSE(validAbsoluteStoragePath("/"));
  EXPECT_FALSE(validAbsoluteStoragePath("relative/path"));
  EXPECT_FALSE(validAbsoluteStoragePath("/a/"));
  EXPECT_FALSE(validAbsoluteStoragePath("/a//b"));
  EXPECT_FALSE(validAbsoluteStoragePath("/./a"));
  EXPECT_FALSE(validAbsoluteStoragePath("/a/../b"));
  EXPECT_FALSE(validAbsoluteStoragePath("/a/."));
  EXPECT_FALSE(validAbsoluteStoragePath("/a/.."));
  EXPECT_FALSE(validAbsoluteStoragePath("/a\\b"));
  EXPECT_FALSE(validAbsoluteStoragePath("/a\nb"));
  std::string tooLong = "/";
  tooLong.append(appruntime::kMaxAppStoragePathBytes, 'a');
  EXPECT_FALSE(validAbsoluteStoragePath(tooLong.c_str()));

  char out[64] = {};
  ASSERT_TRUE(makeStorageTempPath("/data/sub/state", out, sizeof(out)));
  EXPECT_STREQ(out, "/data/sub/state.tmp");
  EXPECT_FALSE(makeStorageTempPath("/data/sub/state", out, 8));

  ASSERT_TRUE(makeStorageParentPath("/data/sub/state", out, sizeof(out)));
  EXPECT_STREQ(out, "/data/sub");
  ASSERT_TRUE(makeStorageParentPath("/file", out, sizeof(out)));
  EXPECT_STREQ(out, "/");
}

struct FakeFs {
  std::map<std::string, std::string> files;
  std::set<std::string> directories;
  std::vector<std::string> calls;
  bool failReplace = false;
  bool failEnsure = false;
};

FakeFs& fakeFs(void* ctx) { return *static_cast<FakeFs*>(ctx); }

bool fakeEnsureDir(void* ctx, const char* path) {
  auto& fs = fakeFs(ctx);
  fs.calls.push_back(std::string("ensure:") + path);
  if (fs.failEnsure) return false;
  fs.directories.insert(path);
  return true;
}

bool fakeRemove(void* ctx, const char* path) {
  auto& fs = fakeFs(ctx);
  fs.calls.push_back(std::string("remove:") + path);
  return fs.files.erase(path) > 0;
}

bool fakeReplace(void* ctx, const char* tmpPath, const char* path) {
  auto& fs = fakeFs(ctx);
  fs.calls.push_back(std::string("replace:") + tmpPath + "->" + path);
  if (fs.failReplace) return false;
  auto it = fs.files.find(tmpPath);
  if (it == fs.files.end()) return false;
  const std::string contents = it->second;
  fs.files.erase(it);
  fs.files[path] = contents;
  return true;
}

StoragePathOps fakeOps(FakeFs& fs) { return {&fs, &fakeEnsureDir, &fakeRemove, &fakeReplace}; }

TEST(AppHostSupport, UnscopedAtomicWritesAndDirectories) {
  FakeFs fs;
  const auto ops = fakeOps(fs);

  char tmpPath[appruntime::kMaxAppStorageTempPathBytes] = {};
  ASSERT_TRUE(prepareStorageWritePath(ops, "/data/sub/state", tmpPath, sizeof(tmpPath)));
  EXPECT_STREQ(tmpPath, "/data/sub/state.tmp");
  EXPECT_EQ(fs.directories.count("/data/sub"), 1u);
  fs.files[tmpPath] = "new payload";
  fs.files["/data/sub/state"] = "old payload";

  ASSERT_TRUE(commitStorageWrite(ops, tmpPath, "/data/sub/state"));
  EXPECT_EQ(fs.files["/data/sub/state"], "new payload");
  EXPECT_EQ(fs.files.count(tmpPath), 0u);

  // Failed replace keeps the previous final file and cleans up the temp file.
  fs.failReplace = true;
  ASSERT_TRUE(prepareStorageWritePath(ops, "/data/sub/state", tmpPath, sizeof(tmpPath)));
  fs.files[tmpPath] = "bad payload";
  EXPECT_FALSE(commitStorageWrite(ops, tmpPath, "/data/sub/state"));
  EXPECT_EQ(fs.files["/data/sub/state"], "new payload");
  EXPECT_EQ(fs.files.count(tmpPath), 0u);
  fs.failReplace = false;

  fs.files["/data/sub/state.tmp"] = "stale";
  EXPECT_TRUE(deleteStoragePath(ops, "/data/sub/state"));
  EXPECT_EQ(fs.files.count("/data/sub/state"), 0u);
  EXPECT_EQ(fs.files.count("/data/sub/state.tmp"), 0u);

  EXPECT_TRUE(mkdirStoragePath(ops, "/data/newdir"));
  EXPECT_EQ(fs.directories.count("/data/newdir"), 1u);
  EXPECT_FALSE(mkdirStoragePath(ops, "relative/dir"));
  EXPECT_FALSE(mkdirStoragePath(ops, "/data/../escape"));
  EXPECT_FALSE(prepareStorageWritePath(ops, "/data/../escape", tmpPath, sizeof(tmpPath)));

  fs.failEnsure = true;
  EXPECT_FALSE(prepareStorageWritePath(ops, "/denied/file", tmpPath, sizeof(tmpPath)));
}

}  // namespace
