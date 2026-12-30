// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <vector>

namespace veyrune::session {

enum class LockPhase {
  Unlocked,
  Locking,         // asked the compositor, not yet confirmed
  Locked,          // waiting for a password
  Authenticating,  // checking one
};

enum class Verdict {
  Success,
  Rejected,  // a wrong password
  Error,     // the check itself failed; never a success
};

enum class CommandType {
  Mark,          // remember that the session must be locked, across restarts
  Lock,          // ask the compositor to lock
  RetryLater,    // call retryLock() after a while
  Unlock,        // end the compositor's lock
  Unmark,        // forget that the session must be locked
  Blank,         // turn the display off
  Wake,          // turn it on
  Authenticate,  // check the password, then call authenticated(attempt, verdict)
  ShowRejected,  // tell the user that the password was wrong
  ShowError,     // tell the user that the check failed
};

struct Command {
  CommandType type;
  std::uint64_t attempt = 0;  // of Authenticate
  bool operator==(const Command&) const = default;
};

// The state of the lock screen: what the events mean and what follows from them,
// without doing any of it. The session is only unlocked by authenticated() with
// a Success for the attempt that is pending, and every request to lock drops
// that attempt.
class LockMachine {
 public:
  using Commands = std::vector<Command>;

  LockPhase phase() const { return phase_; }
  bool displayOn() const { return displayOn_; }

  // At start; mustLock when an earlier locker was marked as locked, as after a
  // crash. The compositor keeps the session locked until then.
  [[nodiscard]] Commands start(bool mustLock);

  // logind asks to lock, as for the power key: a lit display locks and blanks,
  // a blanked one wakes without unlocking.
  [[nodiscard]] Commands lockSignal();
  // Locks and blanks: the user is idle, or the system is about to sleep.
  [[nodiscard]] Commands lockAndBlank();

  // The compositor confirmed that it shows only the lock screen.
  [[nodiscard]] Commands lockConfirmed();
  // The compositor refused or ended the lock.
  [[nodiscard]] Commands lockFinished();
  [[nodiscard]] Commands retryLock();

  // A password was entered.
  [[nodiscard]] Commands submit();
  [[nodiscard]] Commands authenticated(std::uint64_t attempt, Verdict verdict);

  // What the compositor reports about the display.
  void displayChanged(bool on) { displayOn_ = on; }

 private:
  void lock(Commands& commands);
  void dropAttempt();

  LockPhase phase_ = LockPhase::Unlocked;
  bool displayOn_ = true;
  bool blankWhenLocked_ = false;
  std::uint64_t attempt_ = 0;  // of the last Authenticate
};

}  // namespace veyrune::session
