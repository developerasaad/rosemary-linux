// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Authentication/LockMachine.h"

namespace veyrune::auth {

LockMachine::Commands LockMachine::start(bool mustLock) {
  Commands commands;
  if (mustLock) {
    lock(commands);
  }
  return commands;
}

LockMachine::Commands LockMachine::lockSignal() {
  if (displayOn_) {
    return lockAndBlank();
  }
  Commands commands;
  // A blanked but unlocked session, as after another program blanked it, is
  // locked before it shows anything.
  if (phase_ == LockPhase::Unlocked) {
    lock(commands);
  }
  blankWhenLocked_ = false;
  commands.push_back({CommandType::Wake});
  displayOn_ = true;
  return commands;
}

LockMachine::Commands LockMachine::lockAndBlank() {
  Commands commands;
  dropAttempt();
  switch (phase_) {
    case LockPhase::Unlocked:
      lock(commands);
      blankWhenLocked_ = true;
      break;
    case LockPhase::Locking:
      // Blanked once confirmed, so that nothing else shows when it wakes.
      blankWhenLocked_ = true;
      break;
    case LockPhase::Locked:
    case LockPhase::Authenticating:
      if (displayOn_) {
        commands.push_back({CommandType::Blank});
        displayOn_ = false;
      }
      break;
  }
  return commands;
}

LockMachine::Commands LockMachine::lockConfirmed() {
  Commands commands;
  if (phase_ == LockPhase::Locking) {
    phase_ = LockPhase::Locked;
    if (blankWhenLocked_) {
      blankWhenLocked_ = false;
      if (displayOn_) {
        commands.push_back({CommandType::Blank});
        displayOn_ = false;
      }
    }
  }
  return commands;
}

LockMachine::Commands LockMachine::lockFinished() {
  Commands commands;
  if (phase_ != LockPhase::Unlocked) {
    // Not an unlock: ask again.
    dropAttempt();
    phase_ = LockPhase::Locking;
    commands.push_back({CommandType::RetryLater});
  }
  return commands;
}

LockMachine::Commands LockMachine::retryLock() {
  Commands commands;
  if (phase_ == LockPhase::Locking) {
    commands.push_back({CommandType::Lock});
  }
  return commands;
}

LockMachine::Commands LockMachine::submit() {
  Commands commands;
  if (phase_ == LockPhase::Locked && displayOn_) {
    phase_ = LockPhase::Authenticating;
    commands.push_back({CommandType::Authenticate, ++attempt_});
  }
  return commands;
}

LockMachine::Commands LockMachine::authenticated(std::uint64_t attempt, Verdict verdict) {
  Commands commands;
  if (phase_ != LockPhase::Authenticating || attempt != attempt_) {
    return commands;
  }
  if (verdict == Verdict::Success) {
    phase_ = LockPhase::Unlocked;
    commands.push_back({CommandType::Unlock});
    commands.push_back({CommandType::Unmark});
  } else {
    phase_ = LockPhase::Locked;
    commands.push_back(
        {verdict == Verdict::Rejected ? CommandType::ShowRejected : CommandType::ShowError});
  }
  return commands;
}

void LockMachine::lock(Commands& commands) {
  phase_ = LockPhase::Locking;
  commands.push_back({CommandType::Mark});
  commands.push_back({CommandType::Lock});
}

// The result of a pending check no longer unlocks.
void LockMachine::dropAttempt() {
  if (phase_ == LockPhase::Authenticating) {
    phase_ = LockPhase::Locked;
    ++attempt_;
  }
}

}  // namespace veyrune::auth
