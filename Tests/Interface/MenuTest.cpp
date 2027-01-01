// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one menu and what floats over a window: dismissal, order and placement.
#include "Interface/Components/Menu.h"

#include <gtest/gtest.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Harness.h"
#include "Interface/Components/Button.h"
#include "Interface/Components/Overlays.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::toolkit {
namespace {

class MenuTest : public SceneTest {
 protected:
  // A button in the top left corner, below everything that floats.
  Overlays& overlays() {
    Overlay& root = show(std::make_unique<Overlay>());
    Button& below = root.emplace<Button>("Below");
    below.setAlign(Align::Start, Align::Start);
    below.setPreferredSize({120, 60});
    below.setOnClick([this] { ++clicked; });
    Overlays& added = root.emplace<Overlays>();
    scene->resize({kWidth, kHeight});
    return added;
  }

  static MenuRequest request(std::vector<MenuItem> items, const std::string& key = {}) {
    return {.items = std::move(items),
            .anchor = [] { return std::optional(SkRect::MakeXYWH(200, 400, 100, 48)); },
            .key = key};
  }

  // Taps the first item of the menu that is open.
  void tapFirst(Menus& menus) {
    settle();
    const SkRect card = menus.children().front()->bounds();
    // Past the room for the shadow and the menu's own padding.
    tap(card.centerX(), card.top() + 20 + 6 + 24);
  }

  static void press(Menus& menus, std::uint32_t keysym) {
    KeyEvent event;
    event.pressed = true;
    event.keysym = keysym;
    menus.handleKey(event);
  }

  int clicked = 0;
};

TEST_F(MenuTest, ClosesOnATapOutsideThatDoesNothingElse) {
  Overlays& shown = overlays();
  int activated = 0;
  shown.menus().show(request({{.label = "Copy", .activate = [&] { ++activated; }}}));
  settle();
  tap(20, 20);
  EXPECT_FALSE(shown.menus().shown());
  EXPECT_EQ(clicked, 0);
  EXPECT_EQ(activated, 0);
  settle();
  tap(20, 20);
  EXPECT_EQ(clicked, 1);
}

TEST_F(MenuTest, ActivatesOneItemOnceAndCloses) {
  Overlays& shown = overlays();
  int activated = 0;
  shown.menus().show(request({{.label = "Copy", .activate = [&] { ++activated; }}}));
  tapFirst(shown.menus());
  EXPECT_EQ(activated, 1);
  EXPECT_FALSE(shown.menus().shown());
  settle();
  EXPECT_TRUE(shown.menus().children().empty());
}

TEST_F(MenuTest, ActivatesNothingForAnOwnerThatHasGone) {
  Overlays& shown = overlays();
  int activated = 0;
  auto owner = std::make_shared<const int>(0);
  MenuRequest wanted = request({{.label = "Delete", .activate = [&] { ++activated; }}});
  wanted.owner = std::weak_ptr<const void>(owner);
  shown.menus().show(std::move(wanted));
  settle();
  owner.reset();
  tapFirst(shown.menus());
  EXPECT_EQ(activated, 0);
}

TEST_F(MenuTest, KeepsTheMenuThatIsShownForTheSameKey) {
  Overlays& shown = overlays();
  int first = 0;
  int second = 0;
  shown.menus().show(request({{.label = "One", .activate = [&] { ++first; }}}, "k"));
  shown.menus().show(request({{.label = "Two", .activate = [&] { ++second; }}}, "k"));
  tapFirst(shown.menus());
  EXPECT_EQ(first, 1);
  EXPECT_EQ(second, 0);
}

TEST_F(MenuTest, GoesBackThroughTheSubmenuThenTheMenuThenTheDialog) {
  Overlays& shown = overlays();
  shown.dialogs().show({.title = "Rename"});
  shown.menus().show(request({{.label = "Open with", .submenu = {{.label = "Viewer"}}}}));
  settle();
  press(shown.menus(), XKB_KEY_Down);
  press(shown.menus(), XKB_KEY_Right);
  EXPECT_EQ(shown.menus().children().size(), 2U);
  EXPECT_TRUE(shown.back());
  EXPECT_TRUE(shown.menus().shown());
  EXPECT_TRUE(shown.back());
  EXPECT_FALSE(shown.menus().shown());
  EXPECT_TRUE(shown.dialogs().shown());
  EXPECT_TRUE(shown.back());
  EXPECT_FALSE(shown.dialogs().shown());
  EXPECT_FALSE(shown.back());
}

TEST_F(MenuTest, PutsTheMenuAwayWhenADialogIsRaised) {
  Overlays& shown = overlays();
  shown.menus().show(request({{.label = "Copy"}}));
  settle();
  shown.dialogs().show({.title = "Allow this?"});
  EXPECT_FALSE(shown.menus().shown());
  EXPECT_TRUE(shown.dialogs().shown());
}

TEST(MenuPlacementTest, StaysWithinTheRoomAndBesideWhatItBelongsTo) {
  const SkRect room = SkRect::MakeLTRB(8, 40, 385, 800);
  const SkSize size = {200, 300};
  const SkRect low = SkRect::MakeXYWH(300, 700, 60, 48);
  // At the finger, opening up and leftwards where there is no room beyond it.
  const MenuPosition context =
      placeMenu(MenuPlacement::Context, room, low, SkPoint{350, 720}, size);
  EXPECT_EQ(context.rect, SkRect::MakeXYWH(150, 420, 200, 300));
  EXPECT_EQ(context.pivot, SkPoint::Make(350, 720));
  // Below the control, else above it.
  const SkRect high = SkRect::MakeXYWH(40, 100, 300, 48);
  EXPECT_EQ(placeMenu(MenuPlacement::Dropdown, room, high, std::nullopt, size).rect.top(), 148);
  EXPECT_EQ(placeMenu(MenuPlacement::Dropdown, room, low, std::nullopt, size).rect.bottom(), 700);
  // Over the button that opens it.
  const SkRect button = SkRect::MakeXYWH(337, 44, 44, 44);
  EXPECT_EQ(placeMenu(MenuPlacement::Overflow, room, button, std::nullopt, size).rect,
            SkRect::MakeXYWH(181, 44, 200, 300));
  // Never larger than the room.
  EXPECT_TRUE(
      room.contains(placeMenu(MenuPlacement::Context, room, low, std::nullopt, {900, 900}).rect));
}

TEST(MenuItemsTest, DropsSeparatorsThatSeparateNothing) {
  const std::vector<MenuItem> kept = tidied({menuSeparator(),
                                             {.label = "a"},
                                             menuSeparator(),
                                             menuSeparator(),
                                             {.label = "b"},
                                             menuSeparator()});
  ASSERT_EQ(kept.size(), 3U);
  EXPECT_EQ(kept[0].label, "a");
  EXPECT_EQ(kept[1].kind, MenuItem::Kind::Separator);
  EXPECT_EQ(kept[2].label, "b");
}

}  // namespace
}  // namespace veyrune::toolkit
