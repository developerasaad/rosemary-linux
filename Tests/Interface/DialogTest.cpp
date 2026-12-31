// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Dialog.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "Harness.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::toolkit {
namespace {

class DialogTest : public SceneTest {
 protected:
  Dialogs& dialogs() {
    Overlay& root = show(std::make_unique<Overlay>());
    Dialogs& added = root.emplace<Dialogs>();
    scene->resize({kWidth, kHeight});
    return added;
  }
};

TEST_F(DialogTest, ShowsOneDialogForAKey) {
  Dialogs& shown = dialogs();
  int rejected = 0;
  const auto first =
      shown.show({.title = "Forget?", .rejected = [&] { ++rejected; }, .key = "forget"});
  EXPECT_EQ(shown.show({.title = "Forget?", .key = "forget"}), first);
  EXPECT_EQ(rejected, 0);
}

TEST_F(DialogTest, AnswersOnceAndKeepsItsContentUntilItHasLeft) {
  Dialogs& shown = dialogs();
  int rejected = 0;
  shown.show({.title = "Close?", .accept = "Close", .rejected = [&] { ++rejected; }});
  settle();
  shown.reject();
  shown.reject();
  EXPECT_EQ(rejected, 1);
  EXPECT_FALSE(shown.shown());
  EXPECT_TRUE(shown.visible());
  EXPECT_FALSE(shown.children().empty());
  settle();
  EXPECT_FALSE(shown.visible());
  EXPECT_TRUE(shown.children().empty());
}

TEST_F(DialogTest, ReplacesADialogThatIsLeaving) {
  Dialogs& shown = dialogs();
  shown.show({.title = "First"});
  settle();
  shown.reject();
  const auto second = shown.show({.title = "Second"});
  EXPECT_TRUE(shown.shown());
  EXPECT_EQ(shown.children().size(), 1U);
  shown.close(second, false);
  EXPECT_FALSE(shown.visible());
}

TEST_F(DialogTest, LeavesWhenDismissedBeforeItsFirstFrame) {
  Dialogs& shown = dialogs();
  const auto id = shown.show({.title = "Pair?"});
  shown.close(id);
  EXPECT_FALSE(shown.visible());
  EXPECT_TRUE(shown.children().empty());
}

}  // namespace
}  // namespace veyrune::toolkit
