// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Cache.h"

#include <gtest/gtest.h>

#include <string>

#include "Screens.h"
#include "include/core/SkImage.h"

namespace veyrune::toolkit {
namespace {

TEST(ByteCache, EvictsTheLeastRecentlyUsedToStayWithinItsBudget) {
  ByteCache<std::string, int> cache(100);
  cache.insert("a", 1, 40);
  cache.insert("b", 2, 40);
  ASSERT_TRUE(cache.find("a"));
  cache.insert("c", 3, 40);
  EXPECT_FALSE(cache.find("b"));
  ASSERT_TRUE(cache.find("a"));
  EXPECT_EQ(*cache.find("c"), 3);
  EXPECT_EQ(cache.bytes(), 80U);
  cache.insert("a", 4, 90);
  EXPECT_EQ(cache.size(), 1U);
  EXPECT_EQ(cache.bytes(), 90U);
}

TEST(ByteCache, DoesNotKeepWhatIsLargerThanItsBudget) {
  ByteCache<std::string, int> cache(100);
  cache.insert("a", 1, 60);
  cache.insert("big", 2, 101);
  EXPECT_FALSE(cache.find("big"));
  EXPECT_EQ(cache.bytes(), 60U);
}

TEST(ImageCache, CountsThePixelsOfItsImages) {
  const sk_sp<SkImage> icon = sampleIcon(SK_ColorRED, 0);
  const std::size_t bytes = icon->imageInfo().computeMinByteSize();
  ImageCache cache(2 * bytes);
  cache.insert("one", icon);
  cache.insert("two", icon);
  cache.insert("three", icon);
  EXPECT_EQ(cache.size(), 2U);
  EXPECT_EQ(cache.bytes(), 2 * bytes);
  EXPECT_FALSE(cache.find("one"));
  EXPECT_TRUE(cache.find("three"));
}

}  // namespace
}  // namespace veyrune::toolkit
