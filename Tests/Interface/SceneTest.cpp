// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Damage, paging, scrolling and the controls, driven by touch events.
#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <string>

#include "Harness.h"
#include "Interface/Components/Button.h"
#include "Interface/Components/ContextArea.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/QuickSettings/Tile.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/Slider.h"
#include "Interface/Components/Switch.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {
namespace {

class Interaction : public SceneTest {};

// Records the appearance that it was last told of.
class Themed final : public View {
 public:
  void appearanceChanged() override { dark = appearance().dark; }
  bool dark = false;
};

SkIRect areaOf(const View& view) {
  const SkPoint origin = view.originInSurface();
  return SkRect::MakeXYWH(origin.x(), origin.y(), view.size().width(), view.size().height())
      .roundOut();
}

TEST_F(Interaction, TellsEveryViewOfTheAppearance) {
  Overlay& root = show(std::make_unique<Overlay>());
  Themed& nested = root.emplace<Overlay>().emplace<Themed>();
  EXPECT_FALSE(nested.dark);
  scene->setAppearance(Appearance::darkGraphite());
  EXPECT_TRUE(nested.dark);
  // A view added later, or back, learns it as it joins.
  EXPECT_TRUE(root.emplace<Themed>().dark);
}

TEST_F(Interaction, DamagesOnlyWhatChanged) {
  Linear& column = show(std::make_unique<Linear>(Axis::Vertical, 8.0F));
  Label& first = column.emplace<Label>("first");
  Label& second = column.emplace<Label>("second");
  scene->resize({kWidth, kHeight});
  output.damaged.setEmpty();
  second.setText("changed");
  settle(1);
  EXPECT_EQ(output.damaged.getBounds(), areaOf(second));
  EXPECT_FALSE(output.damaged.intersects(areaOf(first)));
  // Changes add up until the next frame takes them.
  first.setColor(ColorRole::Accent);
  EXPECT_TRUE(output.damaged.contains(areaOf(first)));
  EXPECT_TRUE(output.damaged.contains(areaOf(second)));
  output.damaged.setEmpty();
  second.setVisible(false);
  EXPECT_FALSE(output.damaged.isEmpty());
  output.damaged.setEmpty();
  second.setText("unseen");
  EXPECT_TRUE(output.damaged.isEmpty());
}

TEST_F(Interaction, ClipsTheDamageOfScrolledContent) {
  Overlay& root = show(std::make_unique<Overlay>(Insets::all(100)), {300, 500});
  ScrollView& scroll = root.emplace<ScrollView>();
  Label& tall = scroll.setContent(std::make_unique<Label>("content"));
  tall.setPreferredSize({0, 2000});
  scene->resize({300, 500});
  output.damaged.setEmpty();
  tall.invalidate();
  EXPECT_EQ(output.damaged.getBounds(), SkIRect::MakeXYWH(100, 100, 100, 300));
}

std::unique_ptr<Carousel> twoScreens(Button*& button) {
  auto carousel = std::make_unique<Carousel>();
  Overlay& first = carousel->addScreen(std::make_unique<Overlay>(Insets::all(40)));
  button = &first.emplace<Button>("Open");
  button->setAlign(Align::Center, Align::Center);
  carousel->addScreen(std::make_unique<View>());
  return carousel;
}

TEST_F(Interaction, MovesBetweenScreensWithASwipeWithoutClickingItsContent) {
  Button* button = nullptr;
  Carousel& carousel = show(twoScreens(button));
  int clicks = 0;
  int turned = -1;
  button->setOnClick([&] { ++clicks; });
  carousel.setOnScreenChanged([&](int screen) { turned = screen; });
  tap(*button);
  EXPECT_EQ(clicks, 1);
  const float y = kHeight / 2.0F;
  swipe({kWidth / 2.0F, y}, {20, y});
  settle();
  EXPECT_EQ(clicks, 1);
  EXPECT_EQ(turned, 1);
  EXPECT_EQ(carousel.screen(), 1);
  EXPECT_FLOAT_EQ(carousel.children()[1]->offset().x(), -kWidth);
  // A short slow drag stays on the screen.
  swipe({100, y}, {160, y}, 600);
  settle();
  EXPECT_EQ(carousel.screen(), 1);
  EXPECT_FLOAT_EQ(carousel.children()[1]->offset().x(), -kWidth);
}

TEST_F(Interaction, CatchesAMovingPage) {
  Button* button = nullptr;
  Carousel& carousel = show(twoScreens(button));
  const float y = kHeight / 2.0F;
  swipe({300, y}, {100, y});
  settle(3);
  const float moving = carousel.children()[0]->offset().x();
  touch(TouchPhase::Down, 200, y);
  settle(10);
  EXPECT_FLOAT_EQ(carousel.children()[0]->offset().x(), moving);
  touch(TouchPhase::Up, 200, y);
  settle();
  EXPECT_FLOAT_EQ(carousel.children()[0]->offset().x(),
                  -static_cast<float>(carousel.screen()) * kWidth);
}

TEST_F(Interaction, ScrollsAListAndClicksOnlyOnATap) {
  List& list = show(std::make_unique<List>());
  int clicks = 0;
  ListRow* top = nullptr;
  for (int i = 0; i < 40; ++i) {
    ListRow& row = list.addRow(std::make_unique<ListRow>("row " + std::to_string(i)));
    row.setOnClick([&] { ++clicks; });
    top = top ? top : &row;
  }
  scene->resize({kWidth, kHeight});
  swipe({200, 600}, {200, 300});
  EXPECT_GT(list.scrollOffset(), 200);
  settle();
  EXPECT_EQ(clicks, 0);
  EXPECT_LE(list.scrollOffset(), list.maxScrollOffset());
  list.scrollTo(0, false);
  tap(*top);
  EXPECT_EQ(clicks, 1);
  // Past the start it gives a little and springs back.
  swipe({200, 300}, {200, 600});
  EXPECT_LT(list.scrollOffset(), 0);
  settle();
  EXPECT_EQ(list.scrollOffset(), 0);
}

TEST_F(Interaction, LetsAClickReplaceTheRows) {
  List& list = show(std::make_unique<List>());
  int clicks = 0;
  ListRow& row = list.addRow(std::make_unique<ListRow>("join"));
  row.setOnClick([&] {
    ++clicks;
    list.clearRows();
  });
  scene->resize({kWidth, kHeight});
  tap(100, 30);
  EXPECT_EQ(clicks, 1);
  tap(100, 30);
  EXPECT_EQ(clicks, 1);
}

TEST_F(Interaction, GivesAHorizontalDragToTheSliderAndNotThePager) {
  auto root = std::make_unique<Carousel>();
  Overlay& screen = root->addScreen(std::make_unique<Overlay>(Insets::all(20)));
  Slider& slider = screen.emplace<Slider>("Volume");
  slider.setAlign(Align::Stretch, Align::Start);
  root->addScreen(std::make_unique<View>());
  Carousel& carousel = show(std::move(root));
  float reported = 0;
  slider.setOnChange([&](float value) { reported = value; });
  const float width = kWidth - 40;
  swipe({20 + width * 0.9F, 40}, {20 + width * 0.25F, 40});
  settle();
  EXPECT_NEAR(slider.value(), 0.25F, 0.01F);
  EXPECT_EQ(reported, slider.value());
  EXPECT_EQ(carousel.screen(), 0);
  EXPECT_EQ(carousel.children()[0]->offset().x(), 0);
  // The system's value is ignored while the finger holds the slider.
  touch(TouchPhase::Down, 100, 40);
  touch(TouchPhase::Motion, 200, 40);
  const float held = slider.value();
  slider.setValue(0.9F);
  EXPECT_EQ(slider.value(), held);
  touch(TouchPhase::Up, 200, 40);
  slider.setValue(0.9F);
  EXPECT_EQ(slider.value(), 0.9F);
}

TEST_F(Interaction, ShowsOnlyTheStateThatTheOwnerReports) {
  auto root = std::make_unique<Overlay>();
  ToggleTile& tile = root->emplace<ToggleTile>("Wi-Fi");
  tile.setAlign(Align::Stretch, Align::Start);
  show(std::move(root));
  std::optional<bool> asked;
  tile.setOnToggle([&](bool on) { asked = on; });
  tap(tile);
  EXPECT_EQ(asked, true);
  EXPECT_FALSE(tile.checked());
  EXPECT_EQ(tile.semantics().checked, false);
  tile.setEnabled(false);
  asked.reset();
  tap(tile);
  EXPECT_FALSE(asked);
}

TEST_F(Interaction, AsksASwitchToTurnAndTurnsItOnlyWhenTold) {
  auto root = std::make_unique<Overlay>();
  Switch& control = root->emplace<Switch>("Wi-Fi");
  control.setAlign(Align::Start, Align::Start);
  control.setOn(false);
  show(std::move(root));
  std::optional<bool> asked;
  control.setOnToggle([&](bool on) { asked = on; });
  tap(control);
  EXPECT_EQ(asked, true);
  EXPECT_FALSE(control.on());
  control.setOn(true);
  EXPECT_EQ(control.semantics().checked, true);
  settle();
  output.frames = 0;
  output.damaged.setEmpty();
  settle(5);
  EXPECT_EQ(output.frames, 0);
  EXPECT_TRUE(output.damaged.isEmpty());
}

TEST_F(Interaction, DismissesContentThatIsSwipedAway) {
  Overlay& root = show(std::make_unique<Overlay>());
  Swipeable& banner = root.emplace<Swipeable>(Axis::Vertical, -1);
  banner.setAlign(Align::Stretch, Align::Start);
  banner.setContent(std::make_unique<View>()).setPreferredSize({0, 80});
  banner.setOnDismiss([&] { root.remove(banner); });
  scene->resize({kWidth, kHeight});
  swipe({100, 60}, {100, 45}, 400);
  settle();
  runFor(std::chrono::milliseconds(10));
  ASSERT_EQ(root.children().size(), 1U);
  swipe({100, 70}, {100, 5});
  settle();
  runFor(std::chrono::milliseconds(10));
  EXPECT_TRUE(root.children().empty());
}

TEST_F(Interaction, AnimatesAPressAndThenStops) {
  auto root = std::make_unique<Overlay>(Insets::all(20));
  Button& button = root->emplace<Button>("Press");
  button.setAlign(Align::Start, Align::Start);
  show(std::move(root));
  touch(TouchPhase::Down, 30, 30);
  EXPECT_TRUE(button.pressed());
  EXPECT_GT(output.frames, 0);
  settle();
  touch(TouchPhase::Cancel, 30, 30);
  EXPECT_FALSE(button.pressed());
  settle();
  output.frames = 0;
  output.damaged.setEmpty();
  settle(5);
  EXPECT_EQ(output.frames, 0);
  EXPECT_TRUE(output.damaged.isEmpty());
}

TEST_F(Interaction, AsksForTheMenuOfAPlaceOnlyOnALongPressOnEmptySpace) {
  using std::chrono::milliseconds;
  int asked = 0;
  ContextArea& area = show(std::make_unique<ContextArea>(
      [&asked](SkPoint) { ++asked; }, [](SkPoint point) { return point.y() > 100; }));
  area.setContent(std::make_unique<Linear>(Axis::Vertical, 0.0F));
  scene->resize({kWidth, kHeight});
  // Where an item is, and a finger that moves or lifts early.
  touch(TouchPhase::Down, 100, 50);
  runFor(milliseconds(600));
  touch(TouchPhase::Up, 100, 50);
  swipe({100, 300}, {100, 500});
  tap(100, 300);
  runFor(milliseconds(600));
  EXPECT_EQ(asked, 0);
  touch(TouchPhase::Down, 100, 300);
  runFor(milliseconds(600));
  touch(TouchPhase::Up, 100, 300);
  EXPECT_EQ(asked, 1);
}

TEST_F(Interaction, StopsWatchingATouchThatAControlTookForItself) {
  using std::chrono::milliseconds;
  int asked = 0;
  ContextArea& area = show(std::make_unique<ContextArea>([&asked](SkPoint) { ++asked; }));
  Linear& column = area.setContent(std::make_unique<Linear>(Axis::Vertical, 0.0F));
  Slider& slider = column.emplace<Slider>("Volume");
  scene->resize({kWidth, kHeight});
  const SkPoint at =
      slider.originInSurface() + SkPoint{slider.size().width() / 2, slider.size().height() / 2};
  touch(TouchPhase::Down, at.x(), at.y());
  // Far enough to drag, then back to where it began and held there.
  touch(TouchPhase::Motion, at.x() + 8, at.y());
  touch(TouchPhase::Motion, at.x(), at.y());
  runFor(milliseconds(600));
  touch(TouchPhase::Up, at.x(), at.y());
  EXPECT_EQ(asked, 0);
}

TEST_F(Interaction, DragsAHeldControlInsteadOfOpeningItsMenu) {
  using std::chrono::milliseconds;
  int menus = 0;
  int clicks = 0;
  auto root = std::make_unique<Overlay>(Insets::all(20));
  Button& button = root->emplace<Button>("Item");
  button.setAlign(Align::Start, Align::Start);
  button.setOnClick([&clicks] { ++clicks; });
  button.setOnMenu([&menus](SkPoint) { ++menus; });
  button.setOnDrag([this, &button](int touch) {
    DragContent content;
    content.formats = {{kTextDragType, "item"}};
    button.host()->startDrag(button, touch, std::move(content));
  });
  show(std::move(root));

  // Held and let go where it was: the menu, once, and not a click.
  touch(TouchPhase::Down, 30, 30);
  runFor(milliseconds(600));
  EXPECT_EQ(menus, 0);
  touch(TouchPhase::Up, 30, 30);
  EXPECT_EQ(menus, 1);
  EXPECT_EQ(clicks, 0);
  EXPECT_FALSE(output.dragTouch);

  // Held and moved: a drag, and no menu.
  touch(TouchPhase::Down, 30, 30);
  runFor(milliseconds(600));
  touch(TouchPhase::Motion, 30, 90);
  touch(TouchPhase::Up, 30, 90);
  EXPECT_EQ(output.dragTouch, 0);
  EXPECT_EQ(menus, 1);
  EXPECT_EQ(clicks, 0);

  tap(30, 30);
  EXPECT_EQ(clicks, 1);
}

// Takes text drops, and records where the drag went.
class DropZone : public View {
 public:
  std::optional<DragAction> dragOver(const Drag& drag, SkPoint) override {
    return carriesText(drag) ? std::optional(DragAction::Copy) : std::nullopt;
  }
  void dragLeft() override { ++left; }
  void dropped(const Drag& drag, SkPoint) override { taken = drag.data; }
  int left = 0;
  std::string taken;
};

TEST_F(Interaction, RoutesADragToTheViewUnderItAndDropsThere) {
  auto root = std::make_unique<Linear>(Axis::Vertical, 0.0F);
  DropZone& above = root->emplace<DropZone>();
  above.setPreferredSize({0, 100});
  DropZone& below = root->emplace<DropZone>();
  below.setPreferredSize({0, 100});
  show(std::move(root));
  const Drag text{.types = {kTextDragType}, .type = kTextDragType, .data = "words"};
  EXPECT_EQ(scene->dragMoved({10, 50}, text), DragAction::Copy);
  EXPECT_EQ(scene->dragMoved({10, 150}, text), DragAction::Copy);
  EXPECT_EQ(above.left, 1);
  EXPECT_TRUE(scene->drop({10, 150}, text));
  EXPECT_EQ(below.taken, "words");
  EXPECT_TRUE(above.taken.empty());

  // A drag of something that nothing there takes is refused.
  const Drag other{.types = {"image/png"}, .type = "image/png", .data = "x"};
  EXPECT_EQ(scene->dragMoved({10, 50}, other), DragAction::None);
  EXPECT_FALSE(scene->drop({10, 50}, other));
  EXPECT_TRUE(above.taken.empty());
}

}  // namespace
}  // namespace veyrune::toolkit
