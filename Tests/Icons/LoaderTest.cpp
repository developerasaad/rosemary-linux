// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Icons/Loader.h"

#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <utility>

#include "Files.h"
#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "include/core/SkSize.h"

namespace veyrune::icons {
namespace {

using namespace std::chrono_literals;

class LoaderTest : public testing::Test {
 protected:
  Resolver resolver() const { return std::move(Resolver::open(testPaths(data.path()))).value(); }

  TemporaryDirectory data;
  foundation::MainLoop loop;
};

TEST_F(LoaderTest, DecodesOnceAndThenAnswersFromTheCache) {
  Loader loader(loop, resolver());
  const ApplicationIcon icon{.name = "utilities-terminal", .size = 60, .scale = 2.75F};
  int calls = 0;
  sk_sp<SkImage> first;
  const auto done = [&](sk_sp<SkImage> image) {
    first = std::move(image);
    if (++calls == 2) {
      loop.quit();
    }
  };
  EXPECT_FALSE(loader.load(icon, done));
  EXPECT_FALSE(loader.load(icon, done));
  EXPECT_EQ(calls, 0);
  loop.run();
  ASSERT_TRUE(first);
  EXPECT_EQ(first->dimensions(), SkISize::Make(165, 165));
  EXPECT_EQ(loader.load(icon, done).get(), first.get());
  EXPECT_EQ(loader.cache().size(), 1U);
  EXPECT_EQ(calls, 2);
  loader.clear();
  EXPECT_EQ(loader.cache().size(), 0U);
}

TEST_F(LoaderTest, TintsSymbolsAndKeepsEachColourApart) {
  Loader loader(loop, resolver());
  SymbolIcon power{.id = "action/power", .size = 24, .scale = 2.75F, .color = SK_ColorRED};
  int calls = 0;
  const auto done = [&](const sk_sp<SkImage>&) {
    if (++calls == 2) {
      loop.quit();
    }
  };
  EXPECT_FALSE(loader.load(power, done));
  power.color = SK_ColorBLUE;
  EXPECT_FALSE(loader.load(power, done));
  loop.run();
  EXPECT_EQ(loader.cache().size(), 2U);
  EXPECT_EQ(loader.cache().bytes(), 2U * 66 * 66 * 4);
}

TEST_F(LoaderTest, ShowsVetrioForAnIconThatCannotBeDecoded) {
  data.write("pixmaps/zz-broken.png", "not an image");
  Loader loader(loop, resolver());
  sk_sp<SkImage> shown;
  loader.load(ApplicationIcon{.name = "zz-broken", .size = 128}, [&](sk_sp<SkImage> image) {
    shown = std::move(image);
    loop.quit();
  });
  loop.run();
  ASSERT_TRUE(shown);
  EXPECT_EQ(shown->dimensions(), SkISize::Make(128, 128));
}

TEST_F(LoaderTest, GivesAViewMadeAnewTheImageItAsksForAgain) {
  Loader loader(loop, resolver());
  interface::Images images(loader);
  interface::ImageSlot slot;
  int stale = 0;
  sk_sp<SkImage> first;
  sk_sp<SkImage> again;
  const auto ask = [&](const interface::Images::Set& set) {
    images.application(slot, "utilities-terminal", 60, false, set);
  };
  // Asked for again before it is decoded: only the latest view gets it.
  ask([&](const sk_sp<SkImage>&) { ++stale; });
  ask([&](sk_sp<SkImage> image) { first = std::move(image); });
  images.whenSettled([&] { loop.quit(); });
  loop.run();
  ASSERT_TRUE(first);
  EXPECT_EQ(stale, 0);
  // The same request once it is known answers at once.
  ask([&](sk_sp<SkImage> image) { again = std::move(image); });
  EXPECT_EQ(again.get(), first.get());
}

TEST_F(LoaderTest, SetsNothingForWhatWasReplacedOrDestroyed) {
  Loader loader(loop, resolver());
  interface::Images images(loader);
  interface::ImageSlot slot;
  std::optional<interface::ImageSlot> gone(std::in_place);
  int stale = 0;
  sk_sp<SkImage> shown;
  images.application(slot, "utilities-terminal", 60, false,
                     [&](const sk_sp<SkImage>&) { ++stale; });
  images.application(*gone, "web-browser", 60, false, [&](const sk_sp<SkImage>&) { ++stale; });
  gone.reset();
  images.application(slot, "utilities-terminal", 60, true,
                     [&](sk_sp<SkImage> image) { shown = std::move(image); });
  images.whenSettled([&] { loop.quit(); });
  loop.run();
  EXPECT_TRUE(shown);
  EXPECT_EQ(stale, 0);
}

TEST_F(LoaderTest, CallsNothingAfterItIsGone) {
  bool called = false;
  {
    Loader loader(loop, resolver());
    loader.load(ApplicationIcon{.name = "web-browser"},
                [&](const sk_sp<SkImage>&) { called = true; });
  }
  const foundation::Source stop = loop.after(50ms, [&] { loop.quit(); });
  loop.run();
  EXPECT_FALSE(called);
}

}  // namespace
}  // namespace veyrune::icons
