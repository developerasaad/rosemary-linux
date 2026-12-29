// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>
#include <rapidcheck.h>

namespace {

// The design requires at least 100 iterations of every property test.
TEST(Harness, RapidCheckRunsAtLeastAHundredCases) {
  int runs = 0;
  EXPECT_TRUE(rc::check([&runs](int) { ++runs; }));
  EXPECT_GE(runs, 100);
}

}  // namespace
