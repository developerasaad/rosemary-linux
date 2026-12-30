// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The Graphics layer against a real compositor: smoke.sh runs this under a
// headless sway with the phone's resolution and scale. Screenshots come from
// grim, key presses from wtype.
#include <glib.h>
#include <glib/gstdio.h>
#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <memory>
#include <string>

#include "Foundation/Handle.h"
#include "Foundation/MainLoop.h"
#include "Graphics/Display.h"
#include "include/core/SkCanvas.h"

namespace veyrune::graphics {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr double kOutputScale = 2.75;

// Fills the surface with one colour and records what happens to it.
class Painter : public SurfaceDelegate {
 public:
  void onFrame(Surface& surface, Clock::time_point) override {
    ++frames;
    if (animate > 0) {
      --animate;
      surface.requestFrame();
      surface.invalidate(SkIRect::MakeWH(20, 20));
    }
  }
  void onPaint(Surface&, SkCanvas& canvas) override {
    ++paints;
    repainted = canvas.getDeviceClipBounds();
    canvas.drawColor(color);
  }
  void onKey(Surface&, const KeyEvent& event) override { typed += event.text; }

  SkColor color = SK_ColorRED;
  int frames = 0;
  int paints = 0;
  int animate = 0;
  SkIRect repainted = SkIRect::MakeEmpty();  // buffer pixels
  std::string typed;
};

LayerOptions overlay() {
  return {.name = "veyrune-smoke",
          .layer = Layer::Overlay,
          .anchor = anchor::kAll,
          .exclusiveZone = -1};
}

class Graphics : public testing::Test {
 protected:
  void SetUp() override {
    auto connected = Display::connect(loop, [](const foundation::Error& error) {
      ADD_FAILURE() << error.describe();
    });
    ASSERT_TRUE(connected) << connected.error().describe();
    display = std::move(connected).value();
  }

  // Runs the loop for duration, or until done returns true.
  template <typename Done>
  bool runUntil(Done done, std::chrono::milliseconds limit = 5000ms) {
    const auto end = Clock::now() + limit;
    while (!done()) {
      if (Clock::now() >= end) {
        return false;
      }
      const auto tick = loop.after(5ms, [] {});
      g_main_context_iteration(loop.context(), TRUE);
    }
    return true;
  }
  void runFor(std::chrono::milliseconds duration) {
    runUntil([] { return false; }, duration);
  }

  // Invalidates and waits for the paint that follows.
  bool repaint(LayerSurface& surface, const Painter& painter, const SkIRect& rect) {
    const int before = painter.paints;
    surface.invalidate(rect);
    const bool painted = runUntil([&] { return painter.paints > before; });
    runFor(50ms);
    return painted;
  }

  // The colour the output shows at a logical position.
  SkColor screen(int x, int y) {
    EXPECT_TRUE(display->roundtrip());
    runFor(100ms);
    const std::string path = std::string(g_get_tmp_dir()) + "/veyrune-smoke.ppm";
    const char* command[] = {"grim", "-t", "ppm", path.c_str(), nullptr};
    int status = 0;
    EXPECT_TRUE(g_spawn_sync(nullptr, const_cast<char**>(command), nullptr, G_SPAWN_SEARCH_PATH,
                             nullptr, nullptr, nullptr, nullptr, &status, nullptr));
    EXPECT_EQ(status, 0);
    gchar* contents = nullptr;
    gsize length = 0;
    EXPECT_TRUE(g_file_get_contents(path.c_str(), &contents, &length, nullptr));
    const foundation::GCharPtr image(contents);
    g_unlink(path.c_str());
    int width = 0;
    int height = 0;
    int header = 0;
    if (!contents || std::sscanf(contents, "P6 %d %d 255%n", &width, &height, &header) != 2) {
      ADD_FAILURE() << "no screenshot";
      return SK_ColorTRANSPARENT;
    }
    const auto column = static_cast<gsize>(x * kOutputScale);
    const auto row = static_cast<gsize>(y * kOutputScale);
    const gsize offset =
        static_cast<gsize>(header) + 1 + (row * static_cast<gsize>(width) + column) * 3;
    EXPECT_LT(offset + 2, length);
    const auto* rgb = reinterpret_cast<const unsigned char*>(contents) + offset;
    return SkColorSetRGB(rgb[0], rgb[1], rgb[2]);
  }

  static bool swaymsg(const char* command) {
    const char* argv[] = {"swaymsg", "--quiet", command, nullptr};
    int status = 1;
    return g_spawn_sync(nullptr, const_cast<char**>(argv), nullptr, G_SPAWN_SEARCH_PATH, nullptr,
                        nullptr, nullptr, nullptr, &status, nullptr) &&
           status == 0;
  }

  foundation::MainLoop loop;
  std::unique_ptr<Display> display;
};

TEST_F(Graphics, PaintsAtTheOutputScale) {
  Painter painter;
  auto surface = display->createLayerSurface(overlay(), painter);
  // 1080x2400 at 2.75 is about 393x873 logical pixels.
  ASSERT_TRUE(runUntil([&] { return painter.paints > 0 && surface->scale120() == 330; }));
  EXPECT_NEAR(surface->size().width(), 393, 1);
  EXPECT_NEAR(surface->size().height(), 873, 1);
  EXPECT_EQ(screen(200, 400), SK_ColorRED);
}

TEST_F(Graphics, RepaintsOnlyWhatIsDamaged) {
  Painter painter;
  auto surface = display->createLayerSurface(overlay(), painter);
  ASSERT_TRUE(runUntil([&] { return painter.paints > 0 && surface->scale120() == 330; }));
  runFor(100ms);
  // Enough frames for every buffer to have a known age.
  for (int i = 0; i < 8; ++i) {
    ASSERT_TRUE(repaint(*surface, painter, SkIRect::MakeXYWH(10, 10, 20, 20)));
  }
  painter.color = SK_ColorBLUE;
  ASSERT_TRUE(repaint(*surface, painter, SkIRect::MakeXYWH(100, 300, 100, 100)));
  EXPECT_EQ(screen(150, 350), SK_ColorBLUE);
  const bool software = g_strcmp0(g_getenv("VEYRUNE_RENDERER"), "software") == 0;
  const bool partial = painter.repainted.height() < 2000;
  std::printf("repainted %d x %d buffer pixels\n", painter.repainted.width(),
              painter.repainted.height());
  // Without buffer age, EGL repaints everything.
  EXPECT_TRUE(partial || !software);
  EXPECT_EQ(screen(300, 700), partial ? SK_ColorRED : SK_ColorBLUE);
}

TEST_F(Graphics, PacesAnimationsAndThenStops) {
  Painter painter;
  auto surface = display->createLayerSurface(overlay(), painter);
  ASSERT_TRUE(runUntil([&] { return painter.paints > 0 && surface->scale120() == 330; }));
  runFor(100ms);
  const int before = painter.frames;
  const auto start = Clock::now();
  painter.animate = 30;
  surface->requestFrame();
  ASSERT_TRUE(runUntil([&] { return painter.animate == 0; }, 20000ms));
  const auto elapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
  std::printf("30 frames in %lld ms\n", static_cast<long long>(elapsed.count()));
  // At most one frame for each refresh of the 60 Hz output.
  EXPECT_GE(elapsed, 29 * 15ms);
  EXPECT_LE(painter.frames - before, 32);
  runFor(300ms);
  const int idle = painter.frames;
  runFor(500ms);
  EXPECT_EQ(painter.frames, idle);
}

TEST_F(Graphics, StopsDrawingWhileTheDisplayIsOff) {
  Painter painter;
  auto surface = display->createLayerSurface(overlay(), painter);
  ASSERT_TRUE(runUntil([&] { return painter.paints > 0 && surface->scale120() == 330; }));
  ASSERT_TRUE(swaymsg("output HEADLESS-1 power off"));
  runFor(200ms);
  const int before = painter.paints;
  for (int i = 0; i < 20; ++i) {
    surface->invalidate();
    surface->requestFrame();
    runFor(20ms);
  }
  // At most one frame already due when the output went off.
  EXPECT_LE(painter.paints - before, 1);
  const int off = painter.paints;
  ASSERT_TRUE(swaymsg("output HEADLESS-1 power on"));
  EXPECT_TRUE(runUntil([&] { return painter.paints > off; }));
}

TEST_F(Graphics, DeliversKeys) {
  Painter painter;
  LayerOptions options = overlay();
  options.keyboard = KeyboardInteractivity::Exclusive;
  auto surface = display->createLayerSurface(options, painter);
  ASSERT_TRUE(runUntil([&] { return painter.paints > 0; }));
  // wtype waits before typing, so that the new keyboard is bound first.
  const char* command[] = {"wtype", "-s", "500", "Veyrune 7", nullptr};
  ASSERT_TRUE(g_spawn_async(nullptr, const_cast<char**>(command), nullptr, G_SPAWN_SEARCH_PATH,
                            nullptr, nullptr, nullptr, nullptr));
  EXPECT_TRUE(runUntil([&] { return painter.typed == "Veyrune 7"; })) << painter.typed;
  runFor(200ms);
}

TEST_F(Graphics, LocksAndUnlocksTheSession) {
  Painter desktop;
  auto surface = display->createLayerSurface(overlay(), desktop);
  ASSERT_TRUE(runUntil([&] { return desktop.paints > 0; }));
  Painter cover;
  cover.color = SK_ColorBLUE;
  bool locked = false;
  auto lock = display->lockSession(cover, {.locked = [&] { locked = true; }, .finished = {}});
  ASSERT_TRUE(lock) << lock.error().describe();
  ASSERT_TRUE(runUntil([&] { return locked && cover.paints > 0; }));
  runFor(100ms);
  EXPECT_EQ(screen(200, 400), SK_ColorBLUE);
  lock.value()->unlock();
  EXPECT_FALSE(lock.value()->locked());
  runFor(100ms);
  EXPECT_EQ(screen(200, 400), SK_ColorRED);
}

// Last: the session stays locked afterwards.
TEST_F(Graphics, LosingTheLockClientKeepsTheSessionLocked) {
  Painter cover;
  cover.color = SK_ColorBLUE;
  bool locked = false;
  auto lock = display->lockSession(cover, {.locked = [&] { locked = true; }, .finished = {}});
  ASSERT_TRUE(lock) << lock.error().describe();
  ASSERT_TRUE(runUntil([&] { return locked; }));
  lock.value().reset();
  display.reset();
  SetUp();
  Painter desktop;
  desktop.color = SK_ColorGREEN;
  auto surface = display->createLayerSurface(overlay(), desktop);
  runFor(500ms);
  EXPECT_NE(screen(200, 400), SK_ColorGREEN);
}

TEST(GraphicsFailure, ReportsThatNoContextCanBeCreated) {
  foundation::MainLoop loop;
  const auto display = Display::connect(loop, [](const foundation::Error&) {});
  ASSERT_FALSE(display);
  EXPECT_EQ(display.error().source, "egl");
}

}  // namespace
}  // namespace veyrune::graphics
