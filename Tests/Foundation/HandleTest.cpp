// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Foundation/Handle.h"

#include <gtest/gtest.h>

namespace veyrune::foundation {
namespace {

TEST(Handle, OwnsGLibStringsAndVariants) {
  const GCharPtr text(g_strdup("name"));
  EXPECT_STREQ(text.get(), "name");

  const GVariantPtr number(g_variant_ref_sink(g_variant_new_int32(7)));
  EXPECT_EQ(g_variant_get_int32(number.get()), 7);
}

}  // namespace
}  // namespace veyrune::foundation
