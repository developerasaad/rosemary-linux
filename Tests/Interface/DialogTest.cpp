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
  // The first goes on leaving below the second, over the same backdrop.
  EXPECT_EQ(shown.children().size(), 2U);
  settle();
  EXPECT_EQ(shown.children().size(), 1U);
  EXPECT_FLOAT_EQ(shown.backdrop(), 1);
  shown.close(second, false);
  EXPECT_FALSE(shown.visible());
  EXPECT_TRUE(shown.children().empty());
}

TEST_F(DialogTest, LeavesWhereItIsWhileTheRoomChanges) {
  Dialogs& shown = dialogs();
  shown.show({.title = "Join?", .accept = "Join"});
  settle();
  const View& card = *shown.children().front();
  const SkRect placed = card.bounds();
  shown.reject();
  // As when the keyboard goes while the dialog leaves.
  shown.setBottomInset(300);
  settle(3);
  EXPECT_EQ(card.bounds(), placed);
  EXPECT_EQ(card.offset(), SkPoint::Make(0, 0));
  EXPECT_LT(card.opacity(), 1);
  EXPECT_GT(shown.backdrop(), 0);
  EXPECT_LT(shown.backdrop(), 1);
}

TEST_F(DialogTest, TravelsToItsNewPlaceRatherThanJumping) {
  Dialogs& shown = dialogs();
  shown.show({.title = "Join?", .accept = "Join"});
  settle();
  const View& card = *shown.children().front();
  const float top = card.bounds().top();
  shown.setBottomInset(300);
  settle(1);
  EXPECT_LT(card.bounds().top(), top);
  EXPECT_GT(card.offset().y(), 0);
  settle();
  EXPECT_EQ(card.offset().y(), 0);
}

TEST_F(DialogTest, ClosesAMenuOnATapOutside) {
  Dialogs& shown = dialogs();
  int rejected = 0;
  shown.show(
      {.title = "Power", .reject = {}, .rejected = [&] { ++rejected; }, .dismissible = true});
  settle();
  const SkRect card = shown.children().front()->bounds();
  tap(card.centerX(), card.top() + 4);
  EXPECT_EQ(rejected, 0);
  tap(10, 10);
  EXPECT_EQ(rejected, 1);
}

TEST_F(DialogTest, LeavesWhenDismissedBeforeItsFirstFrame) {
  Dialogs& shown = dialogs();
  const auto id = shown.show({.title = "Pair?"});
  shown.close(id);
  EXPECT_FALSE(shown.visible());
  EXPECT_TRUE(shown.children().empty());
}

TEST_F(DialogTest, GrowsOutOfItsControlWithItsContentAndGivesItBack) {
  Overlay& root = show(std::make_unique<Overlay>());
  View& control = root.emplace<View>();
  control.setAlign(Align::Start, Align::Start);
  control.setPreferredSize({120, 60});
  Dialogs& shown = root.emplace<Dialogs>();
  scene->resize({kWidth, kHeight});
  shown.show({.title = "Wi-Fi", .accept = "Settings", .origin = [&control] {
                return std::optional<DialogOrigin>({.view = &control, .radius = 12});
              }});
  // The control is shown by the dialog instead of in its place.
  EXPECT_TRUE(control.ghosted());
  settle(4);
  const View& clip = *shown.children().front()->children().front();
  const View& content = *clip.children().front();
  EXPECT_LT(content.scale(), 1);
  EXPECT_GT(content.scale(), 120.0F / 420);
  settle();
  EXPECT_NEAR(content.scale(), 1, 0.001);
  EXPECT_NEAR(content.offset().x(), 0, 0.5);
  EXPECT_NEAR(content.offset().y(), 0, 0.5);
  shown.reject();
  settle();
  EXPECT_FALSE(control.ghosted());
}

}  // namespace
}  // namespace veyrune::toolkit
