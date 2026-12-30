// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Gestures.h"

#include <gtest/gtest.h>
#include <rapidcheck.h>

#include <array>
#include <cstddef>
#include <iostream>
#include <optional>
#include <ostream>
#include <vector>

namespace veyrune::ui {
namespace {

TouchEvent at(TouchPhase phase, float x, float y, int milliseconds, int id = 0) {
  return {phase, id, {x, y}, Millis(milliseconds)};
}

TEST(Tap, IsATouchThatDoesNotMove) {
  TapRecognizer tap;
  EXPECT_FALSE(tap.handle(at(TouchPhase::Down, 10, 10, 0)));
  EXPECT_FALSE(tap.handle(at(TouchPhase::Motion, 14, 12, 20)));
  EXPECT_TRUE(tap.handle(at(TouchPhase::Up, 14, 12, 40)));
  tap.handle(at(TouchPhase::Down, 10, 10, 100));
  tap.handle(at(TouchPhase::Motion, 60, 10, 120));
  EXPECT_FALSE(tap.handle(at(TouchPhase::Up, 10, 10, 140)));
}

TEST(Drag, ReportsTheTravelAndVelocityAlongItsAxis) {
  DragRecognizer drag(Axis::Horizontal);
  drag.handle(at(TouchPhase::Down, 200, 100, 0));
  EXPECT_EQ(drag.handle(at(TouchPhase::Motion, 180, 102, 16)), DragRecognizer::State::Dragging);
  drag.handle(at(TouchPhase::Motion, 140, 103, 32));
  EXPECT_EQ(drag.translation(), -40);
  EXPECT_EQ(drag.handle(at(TouchPhase::Up, 100, 103, 48)), DragRecognizer::State::Finished);
  EXPECT_NEAR(drag.velocity(), -2083, 5);
}

TEST(Drag, LeavesTheOtherAxisAndDirectionAlone) {
  DragRecognizer sideways(Axis::Horizontal);
  sideways.handle(at(TouchPhase::Down, 0, 0, 0));
  EXPECT_EQ(sideways.handle(at(TouchPhase::Motion, 3, 30, 16)), DragRecognizer::State::Failed);
  DragRecognizer upwards(Axis::Vertical, 8, -1);
  upwards.handle(at(TouchPhase::Down, 0, 100, 0));
  EXPECT_EQ(upwards.handle(at(TouchPhase::Motion, 0, 130, 16)), DragRecognizer::State::Failed);
}

TEST(Drag, HasNoVelocityAfterTheFingerRested) {
  DragRecognizer drag(Axis::Vertical);
  drag.handle(at(TouchPhase::Down, 0, 300, 0));
  drag.handle(at(TouchPhase::Motion, 0, 200, 16));
  drag.handle(at(TouchPhase::Up, 0, 200, 400));
  EXPECT_EQ(drag.velocity(), 0);
}

TEST(LongPress, FiresOnceAtItsDeadline) {
  LongPressRecognizer press(Millis(500));
  press.handle(at(TouchPhase::Down, 5, 5, 100));
  ASSERT_EQ(press.deadline(), Millis(600));
  EXPECT_FALSE(press.advance(Millis(599)));
  EXPECT_TRUE(press.advance(Millis(600)));
  EXPECT_FALSE(press.advance(Millis(700)));
  press.handle(at(TouchPhase::Down, 5, 5, 1000));
  press.handle(at(TouchPhase::Motion, 50, 5, 1100));
  EXPECT_FALSE(press.deadline());
}

EdgeSwipeRecognizer bottomEdge() { return EdgeSwipeRecognizer({.edgeTop = 0}); }

TEST(EdgeSwipe, GoesHomeWhenLiftedPastTheThreshold) {
  auto edge = bottomEdge();
  edge.handle(at(TouchPhase::Down, 200, 10, 0));
  EXPECT_EQ(edge.handle(at(TouchPhase::Motion, 200, -60, 30)), EdgeSwipe::None);
  EXPECT_EQ(edge.travel(), 70);
  EXPECT_EQ(edge.handle(at(TouchPhase::Up, 200, -90, 60)), EdgeSwipe::Home);
}

TEST(EdgeSwipe, OpensTheSwitcherWhenHeld) {
  auto edge = bottomEdge();
  edge.handle(at(TouchPhase::Down, 200, 10, 0));
  edge.handle(at(TouchPhase::Motion, 200, -100, 50));
  ASSERT_EQ(edge.deadline(), Millis(270));
  EXPECT_EQ(edge.advance(Millis(269)), EdgeSwipe::None);
  EXPECT_EQ(edge.advance(Millis(270)), EdgeSwipe::Switcher);
  // The touch has had its result.
  EXPECT_EQ(edge.handle(at(TouchPhase::Up, 200, -100, 300)), EdgeSwipe::None);
}

TEST(EdgeSwipe, IgnoresOtherTouches) {
  EdgeSwipeRecognizer edge({.edgeTop = 800});
  edge.handle(at(TouchPhase::Down, 200, 700, 0));
  EXPECT_EQ(edge.handle(at(TouchPhase::Up, 200, 500, 30)), EdgeSwipe::None);
  edge.handle(at(TouchPhase::Down, 200, 850, 100));
  EXPECT_EQ(edge.handle(at(TouchPhase::Up, 200, 830, 130)), EdgeSwipe::None);
  edge.handle(at(TouchPhase::Down, 200, 850, 200));
  EXPECT_EQ(edge.handle(at(TouchPhase::Cancel, 200, 600, 0)), EdgeSwipe::None);
}

// An integer in [low, high) over the whole range at every size of RapidCheck,
// whose nominal size is 100.
rc::Gen<int> within(int low, int high) { return rc::gen::resize(100, rc::gen::inRange(low, high)); }

// What happens next on the surface.
enum class Action { Move, Lift, Cancel, Wait, WaitForDeadline };

struct Step {
  int finger;  // one of two; a finger that is up touches instead of moving or lifting
  Action action;
  int startY;  // where a new touch starts
  int dx;
  int dy;
  bool jitter;  // the finger moves by a sixteenth of dx and dy, as one holding still
  int elapsed;  // milliseconds since the previous step
  bool pause;   // twelve times as long
};

// For the counterexample of a failing run.
std::ostream& operator<<(std::ostream& out, const Step& step) {
  constexpr std::array<const char*, 5> kNames = {"Move", "Lift", "Cancel", "Wait",
                                                 "WaitForDeadline"};
  return out << kNames.at(static_cast<std::size_t>(step.action)) << " finger " << step.finger
             << " startY " << step.startY << " by " << step.dx << ',' << step.dy
             << (step.jitter ? "/16" : "") << " after " << step.elapsed * (step.pause ? 12 : 1);
}

// Traces of two fingers on an EdgeSwipeRecognizer, and what each result must
// have been preceded by. The recogniser follows the first finger that touches
// the edge area, until that touch ends or has its result.
class Trace {
 public:
  explicit Trace(EdgeSwipeRecognizer::Options options) : options_(options), edge_(options) {}

  void take(const Step& step) {
    std::cerr << "take " << step << std::endl;
    now_ += Millis(step.elapsed * (step.pause ? 12 : 1));
    if (step.action == Action::Wait || step.action == Action::WaitForDeadline) {
      const std::optional<Millis> deadline = edge_.deadline();
      if (step.action == Action::WaitForDeadline && deadline && *deadline > now_) {
        now_ = *deadline;
      }
      std::cerr << "advance" << std::endl;
      const EdgeSwipe waited = edge_.advance(now_);
      std::cerr << "check " << static_cast<int>(waited) << std::endl;
      check(waited, owner_, nullptr);
      std::cerr << "checked" << std::endl;
      return;
    }
    Finger& finger = fingers_.at(static_cast<std::size_t>(step.finger));
    TouchEvent event{TouchPhase::Down, step.finger, finger.position, now_};
    if (!finger.down) {
      event.position = {200, static_cast<float>(step.startY)};
      finger = Finger{.down = true, .start = event.position, .position = event.position};
      if (!owner_ && event.position.y() >= options_.edgeTop) {
        owner_ = step.finger;
      }
    } else if (step.action == Action::Cancel) {
      event.phase = TouchPhase::Cancel;
    } else {
      const int scale = step.jitter ? 16 : 1;
      event.phase = step.action == Action::Lift ? TouchPhase::Up : TouchPhase::Motion;
      event.position.offset(static_cast<float>(step.dx / scale),
                            static_cast<float>(step.dy / scale));
    }
    std::cerr << "handle" << std::endl;
    const EdgeSwipe result = edge_.handle(event);
    std::cerr << "check " << static_cast<int>(result) << std::endl;
    check(result, step.finger, &event);
    std::cerr << "record" << std::endl;
    finger.position = event.position;
    finger.samples.push_back({event.time, event.position});
    if (finger.start.y() < options_.edgeTop &&
        finger.start.y() - finger.position.y() >= options_.threshold) {
      sweptElsewhere_ = true;
    }
    if (event.phase == TouchPhase::Up || event.phase == TouchPhase::Cancel) {
      finger.down = false;
      if (owner_ == step.finger) {
        owner_.reset();
      }
    }
  }

  int homes() const { return homes_; }
  int switchers() const { return switchers_; }
  // Some touch travelled past the threshold from above the edge area.
  bool sweptElsewhere() const { return sweptElsewhere_; }

 private:
  struct Sample {
    Millis time;
    SkPoint position;
  };
  struct Finger {
    bool down = false;
    SkPoint start = {0, 0};
    SkPoint position = {0, 0};
    std::vector<Sample> samples = {};  // of this touch, before the current event
  };

  // The result of an event of a finger, or of advance() when event is null.
  void check(EdgeSwipe result, std::optional<int> id, const TouchEvent* event) {
    if (result == EdgeSwipe::None) {
      return;
    }
    std::cerr << "id " << id.value_or(-1) << " owner " << owner_.value_or(-1) << std::endl;
    // Only the followed touch has a result, and it has at most one.
    RC_ASSERT(id.has_value());
    RC_ASSERT(id == owner_);
    const Finger& finger = fingers_.at(static_cast<std::size_t>(*id));
    RC_ASSERT(finger.start.y() >= options_.edgeTop);
    RC_ASSERT(event == nullptr || event->phase != TouchPhase::Cancel);
    std::cerr << "start " << finger.start.y() << " top " << options_.edgeTop << " samples "
              << finger.samples.size() << std::endl;
    if (result == EdgeSwipe::Home) {
      // Lifted past the threshold.
      RC_ASSERT(event != nullptr && event->phase == TouchPhase::Up);
      RC_ASSERT(finger.start.y() - event->position.y() >= options_.threshold);
      ++homes_;
    } else {
      // Past the threshold, and still for the hold time until now.
      RC_ASSERT(!finger.samples.empty());
      const SkPoint last = finger.samples.back().position;
      RC_ASSERT(finger.start.y() - last.y() >= options_.threshold);
      std::cerr << "last " << last.y() << " threshold " << options_.threshold << std::endl;
      const Millis since = (event != nullptr ? event->time : now_) - options_.hold;
      RC_ASSERT(finger.samples.front().time <= since);
      std::cerr << "since " << since.count() << " front " << finger.samples.front().time.count()
                << std::endl;
      for (auto sample = finger.samples.rbegin(); sample != finger.samples.rend(); ++sample) {
        RC_ASSERT(SkPoint::Distance(sample->position, last) <= 2 * options_.holdSlop + 0.01F);
        if (sample->time <= since) {
          break;  // where the finger was when the hold time began
        }
      }
      std::cerr << "still" << std::endl;
      ++switchers_;
    }
    owner_.reset();
  }

  EdgeSwipeRecognizer::Options options_;
  EdgeSwipeRecognizer edge_;
  std::array<Finger, 2> fingers_;
  std::optional<int> owner_;
  Millis now_{0};
  int homes_ = 0;
  int switchers_ = 0;
  bool sweptElsewhere_ = false;
};

rc::Gen<std::vector<Step>> steps() {
  const auto action = rc::gen::weightedElement<Action>({{8, Action::Move},
                                                        {3, Action::Lift},
                                                        {1, Action::Cancel},
                                                        {1, Action::Wait},
                                                        {2, Action::WaitForDeadline}});
  return rc::gen::container<std::vector<Step>>(rc::gen::build<Step>(
      rc::gen::set(&Step::finger, within(0, 2)), rc::gen::set(&Step::action, action),
      rc::gen::set(&Step::startY, within(740, 900)), rc::gen::set(&Step::dx, within(-40, 41)),
      rc::gen::set(&Step::dy, within(-120, 41)),
      rc::gen::set(&Step::jitter, rc::gen::weightedElement<bool>({{2, false}, {1, true}})),
      rc::gen::set(&Step::elapsed, within(1, 40)),
      rc::gen::set(&Step::pause, rc::gen::weightedElement<bool>({{3, false}, {1, true}}))));
}

// Feature: veyrune-system, Property 5: bottom edge gestures are unambiguous.
// **Validates: Requirements 14.3, 14.4**
TEST(EdgeSwipe, BottomEdgeGesturesAreUnambiguous) {
  int homeRuns = 0;
  int switcherRuns = 0;
  int sweptElsewhereRuns = 0;
  EXPECT_TRUE(rc::check([&] {
    std::cerr << "run" << std::endl;
    Trace trace({.edgeTop = static_cast<float>(*within(760, 861)),
                 .threshold = static_cast<float>(*within(16, 81)),
                 .holdSlop = static_cast<float>(*within(0, 17)),
                 .hold = Millis(*within(50, 401))});
    std::cerr << "generate" << std::endl;
    const std::vector<Step> events = *steps();
    std::cerr << "generated " << events.size() << std::endl;
    for (const Step& step : events) {
      trace.take(step);
    }
    std::cerr << "ran" << std::endl;
    homeRuns += trace.homes() > 0 ? 1 : 0;
    switcherRuns += trace.switchers() > 0 ? 1 : 0;
    sweptElsewhereRuns += trace.sweptElsewhere() ? 1 : 0;
  }));
  // The property would hold vacuously if runs rarely reached a gesture, or never
  // swept upwards away from the edge.
  EXPECT_GE(homeRuns, 10);
  EXPECT_GE(switcherRuns, 10);
  EXPECT_GE(sweptElsewhereRuns, 10);
}

}  // namespace
}  // namespace veyrune::ui
