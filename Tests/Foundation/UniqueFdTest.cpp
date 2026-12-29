// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Foundation/UniqueFd.h"

#include <fcntl.h>
#include <gtest/gtest.h>

#include <utility>

namespace veyrune::foundation {
namespace {

int openNull() { return open("/dev/null", O_RDONLY | O_CLOEXEC); }

bool isOpen(int fd) { return fcntl(fd, F_GETFD) != -1; }

TEST(UniqueFd, ClosesItsDescriptorWhenDestroyed) {
  int raw = -1;
  {
    const UniqueFd fd(openNull());
    ASSERT_TRUE(fd);
    raw = fd.get();
    EXPECT_TRUE(isOpen(raw));
  }
  EXPECT_FALSE(isOpen(raw));
}

TEST(UniqueFd, MovingTransfersOwnershipAndClosesTheReplacedDescriptor) {
  UniqueFd first(openNull());
  UniqueFd second(openNull());
  const int kept = first.get();
  const int replaced = second.get();

  second = std::move(first);
  EXPECT_EQ(second.get(), kept);
  EXPECT_TRUE(isOpen(kept));
  EXPECT_FALSE(isOpen(replaced));

  UniqueFd& same = second;
  second = std::move(same);
  EXPECT_EQ(second.get(), kept);
  EXPECT_TRUE(isOpen(kept));
}

TEST(UniqueFd, ReleasingLeavesTheDescriptorOpen) {
  UniqueFd fd(openNull());
  const int raw = fd.release();
  EXPECT_FALSE(fd);
  EXPECT_TRUE(isOpen(raw));
  fd.reset(raw);
  fd.reset();
  EXPECT_FALSE(isOpen(raw));
}

}  // namespace
}  // namespace veyrune::foundation
