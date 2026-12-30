// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Authentication/LockMachine.h"

#include <gtest/gtest.h>
#include <rapidcheck.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <ostream>
#include <utility>
#include <vector>

namespace veyrune::auth {
namespace {

using Commands = LockMachine::Commands;
using Type = CommandType;

TEST(LockMachine, LocksBlanksAndWakesOnThePowerKeyAndUnlocksOnSuccess) {
  LockMachine machine;
  EXPECT_EQ(machine.start(false), Commands{});
  EXPECT_EQ(machine.lockSignal(), (Commands{{Type::Mark}, {Type::Lock}}));
  EXPECT_EQ(machine.lockConfirmed(), Commands{{Type::Blank}});
  EXPECT_EQ(machine.submit(), Commands{}) << "nothing is entered on a dark display";
  EXPECT_EQ(machine.lockSignal(), Commands{{Type::Wake}});
  EXPECT_EQ(machine.phase(), LockPhase::Locked);
  EXPECT_EQ(machine.submit(), (Commands{{Type::Authenticate, 1}}));
  EXPECT_EQ(machine.authenticated(1, Verdict::Success), (Commands{{Type::Unlock}, {Type::Unmark}}));
  EXPECT_EQ(machine.phase(), LockPhase::Unlocked);
}

TEST(LockMachine, KeepsTheSessionLockedOnAWrongPasswordAndOnAnError) {
  LockMachine machine;
  static_cast<void>(machine.start(true));
  static_cast<void>(machine.lockConfirmed());
  static_cast<void>(machine.submit());
  EXPECT_EQ(machine.authenticated(1, Verdict::Rejected), Commands{{Type::ShowRejected}});
  static_cast<void>(machine.submit());
  EXPECT_EQ(machine.authenticated(2, Verdict::Error), Commands{{Type::ShowError}});
  EXPECT_EQ(machine.phase(), LockPhase::Locked);
}

TEST(LockMachine, DropsAPendingPasswordWhenAskedToLockAgain) {
  LockMachine machine;
  static_cast<void>(machine.start(true));
  static_cast<void>(machine.lockConfirmed());
  static_cast<void>(machine.submit());
  EXPECT_EQ(machine.lockSignal(), Commands{{Type::Blank}});
  EXPECT_EQ(machine.authenticated(1, Verdict::Success), Commands{});
  EXPECT_EQ(machine.phase(), LockPhase::Locked);
}

TEST(LockMachine, AsksAgainWhenTheCompositorRefusesTheLock) {
  LockMachine machine;
  static_cast<void>(machine.lockSignal());
  EXPECT_EQ(machine.lockFinished(), Commands{{Type::RetryLater}});
  EXPECT_EQ(machine.retryLock(), Commands{{Type::Lock}});
  EXPECT_EQ(machine.phase(), LockPhase::Locking);
}

TEST(LockMachine, IgnoresAPendingPasswordWhenTheCompositorEndsTheLock) {
  LockMachine machine;
  static_cast<void>(machine.start(true));
  static_cast<void>(machine.lockConfirmed());
  static_cast<void>(machine.submit());
  EXPECT_EQ(machine.lockFinished(), Commands{{Type::RetryLater}});
  EXPECT_EQ(machine.authenticated(1, Verdict::Success), Commands{});
  EXPECT_EQ(machine.phase(), LockPhase::Locking);
}

// Everything that can happen to the lock screen of a session.
enum class Event {
  LockSignal,
  Idle,
  Sleep,
  Confirm,  // the compositor confirms the lock
  Finish,   // the compositor refuses or ends the lock
  Retry,
  Submit,
  Success,
  Rejected,
  Error,
  Restart,  // the lock client exits and systemd starts another
  DisplayOn,
  DisplayOff,
};

struct Step {
  Event event;
  int attempt;  // which of the pending results arrives, 0 the latest
};

// For the counterexample of a failing run.
std::ostream& operator<<(std::ostream& out, const Step& step) {
  constexpr std::array<const char*, 13> kNames = {
      "LockSignal", "Idle",     "Sleep", "Confirm", "Finish",    "Retry",     "Submit",
      "Success",    "Rejected", "Error", "Restart", "DisplayOn", "DisplayOff"};
  return out << kNames.at(static_cast<std::size_t>(step.event)) << '/' << step.attempt;
}

// The compositor, display, marker file and PAM around a LockMachine, doing what
// the commands say as LockService does.
class Session {
 public:
  Session() { apply(machine_.start(false)); }

  void take(const Step& step) {
    ++now_;
    const bool wasLocked = compositorLocked_;
    std::optional<std::size_t> successSubmitted;
    switch (step.event) {
      case Event::LockSignal:
        if (lit_ || !compositorLocked_) {
          lockRequested_ = now_;
        }
        apply(machine_.lockSignal());
        break;
      case Event::Idle:
      case Event::Sleep:
        lockRequested_ = now_;
        apply(machine_.lockAndBlank());
        break;
      case Event::Confirm:
        if (object_ == LockObject::Requested) {
          object_ = LockObject::Confirmed;
          apply(machine_.lockConfirmed());
        }
        break;
      case Event::Finish:
        // The compositor keeps the session locked.
        if (object_ != LockObject::None) {
          object_ = LockObject::None;
          apply(machine_.lockFinished());
        }
        break;
      case Event::Retry:
        if (retryScheduled_) {
          retryScheduled_ = false;
          apply(machine_.retryLock());
        }
        break;
      case Event::Submit:
        apply(machine_.submit());
        break;
      case Event::Success:
      case Event::Rejected:
      case Event::Error: {
        if (checks_.empty()) {
          break;
        }
        auto check = checks_.end();
        for (int i = 0; i <= step.attempt % static_cast<int>(checks_.size()); ++i) {
          --check;
        }
        const auto [attempt, submitted] = *check;
        checks_.erase(check);
        const Verdict verdict = step.event == Event::Success    ? Verdict::Success
                                : step.event == Event::Rejected ? Verdict::Rejected
                                                                : Verdict::Error;
        if (verdict == Verdict::Success) {
          successSubmitted = submitted;
        }
        apply(machine_.authenticated(attempt, verdict));
        break;
      }
      case Event::Restart:
        // The compositor keeps the session locked; running checks die with the
        // process.
        machine_ = LockMachine();
        object_ = LockObject::None;
        retryScheduled_ = false;
        checks_.clear();
        if (marker_) {
          lockRequested_ = now_;
        }
        machine_.displayChanged(lit_);
        apply(machine_.start(marker_));
        break;
      case Event::DisplayOn:
      case Event::DisplayOff:
        lit_ = step.event == Event::DisplayOn;
        machine_.displayChanged(lit_);
        break;
    }

    // The session unlocks only on a PAM success, of a password that was entered
    // after the last request to lock.
    if (wasLocked && !compositorLocked_) {
      RC_ASSERT(successSubmitted.has_value());
      RC_ASSERT(*successSubmitted > lockRequested_);
      ++unlocks_;
    }
    // A locked session is remembered, so that a restart locks it again.
    RC_ASSERT(!compositorLocked_ || marker_);
    // The machine never believes in an unlock that did not happen.
    RC_ASSERT((machine_.phase() == LockPhase::Unlocked) == !compositorLocked_);
  }

  int unlocks() const { return unlocks_; }

 private:
  enum class LockObject { None, Requested, Confirmed };

  void apply(const Commands& commands) {
    for (const Command& command : commands) {
      switch (command.type) {
        case Type::Mark:
          marker_ = true;
          break;
        case Type::Lock:
          object_ = LockObject::Requested;
          compositorLocked_ = true;
          break;
        case Type::RetryLater:
          retryScheduled_ = true;
          break;
        case Type::Unlock:
          // Only a confirmed lock can be ended.
          if (object_ == LockObject::Confirmed) {
            compositorLocked_ = false;
            object_ = LockObject::None;
          }
          break;
        case Type::Unmark:
          marker_ = false;
          break;
        case Type::Blank:
          lit_ = false;
          break;
        case Type::Wake:
          lit_ = true;
          break;
        case Type::Authenticate:
          checks_.emplace(command.attempt, now_);
          break;
        case Type::ShowRejected:
        case Type::ShowError:
          break;
      }
    }
  }

  LockMachine machine_;
  LockObject object_ = LockObject::None;
  bool compositorLocked_ = false;
  bool marker_ = false;
  bool lit_ = true;
  bool retryScheduled_ = false;
  std::map<std::uint64_t, std::size_t> checks_;  // attempt to the step of its submit
  std::size_t now_ = 0;
  std::size_t lockRequested_ = 0;
  int unlocks_ = 0;
};

rc::Gen<std::vector<Step>> steps() {
  const auto event = rc::gen::weightedElement<Event>({{4, Event::LockSignal},
                                                      {1, Event::Idle},
                                                      {1, Event::Sleep},
                                                      {6, Event::Confirm},
                                                      {1, Event::Finish},
                                                      {2, Event::Retry},
                                                      {6, Event::Submit},
                                                      {4, Event::Success},
                                                      {2, Event::Rejected},
                                                      {1, Event::Error},
                                                      {2, Event::Restart},
                                                      {1, Event::DisplayOn},
                                                      {1, Event::DisplayOff}});
  const auto trace = rc::gen::container<std::vector<Step>>(rc::gen::build<Step>(
      rc::gen::set(&Step::event, event), rc::gen::set(&Step::attempt, rc::gen::inRange(0, 3))));
  // Long traces: an unlock needs a lock, its confirmation, a wake, a password
  // and its success in this order, which short ones rarely reach.
  return rc::gen::scale(4.0, trace);
}

// Feature: veyrune-system, Property 1: locked sessions stay locked.
// **Validates: Requirements 12.2, 12.4, 12.5**
TEST(LockMachine, LockedSessionsStayLocked) {
  int unlockingRuns = 0;
  EXPECT_TRUE(rc::check([&unlockingRuns] {
    const std::vector<Step> events = *steps();
    Session session;
    for (const Step& step : events) {
      session.take(step);
    }
    if (session.unlocks() > 0) {
      ++unlockingRuns;
    }
  }));
  // The property would hold vacuously if no run ever unlocked.
  EXPECT_GE(unlockingRuns, 10);
}

}  // namespace
}  // namespace veyrune::auth
