// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Foundation/Result.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <utility>
#include <variant>

namespace veyrune::foundation {
namespace {

TEST(Result, HoldsAValueOrAnError) {
  const Result<int> value = 7;
  ASSERT_TRUE(value);
  EXPECT_EQ(value.value(), 7);
  EXPECT_THROW(static_cast<void>(value.error()), std::bad_variant_access);

  const Result<int> failure = Error{"backlight", "no device"};
  ASSERT_FALSE(failure);
  EXPECT_EQ(failure.error().describe(), "backlight: no device");
  EXPECT_THROW(static_cast<void>(failure.value()), std::bad_variant_access);
}

TEST(Result, MovesOutAValueThatCannotBeCopied) {
  Result<std::unique_ptr<int>> result = std::make_unique<int>(7);
  const std::unique_ptr<int> value = std::move(result).value();
  EXPECT_EQ(*value, 7);
}

TEST(Result, WithoutAValueReportsSuccessOrTheError) {
  EXPECT_TRUE(Result<void>{});

  const Result<void> failure = Error{"audio", "not connected"};
  ASSERT_FALSE(failure);
  EXPECT_EQ(failure.error().source, "audio");
  EXPECT_EQ(failure.error().message, "not connected");
}

TEST(Result, TakesTheMessageOfAGError) {
  GErrorPtr error(g_error_new_literal(g_quark_from_static_string("test"), 1, "refused"));
  EXPECT_EQ(toError("network", std::move(error)).describe(), "network: refused");
  EXPECT_EQ(toError("network", nullptr).describe(), "network: unknown error");
}

}  // namespace
}  // namespace veyrune::foundation
