// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Core/Core.h"

#include <glib.h>

#include <chrono>
#include <utility>

#include "Services/Configuration/Setup/Setup.h"

namespace veyrune::core {
namespace {

using namespace std::chrono_literals;

constexpr auto kLongPress = 600ms;
constexpr std::int64_t kTouchInterval = 1000000;  // microseconds

}  // namespace

Services::Services(foundation::MainLoop& loop)
    : network(loop),
      audio(loop),
      notifications(loop),
      preferences(services::Preferences::userFile()) {}

Core::Core(foundation::MainLoop& loop, Options options)
    : loop_(loop), options_(std::move(options)), services_(loop) {
  if (options_.greeter) {
    auto greetd =
        std::make_unique<auth::GreetdAuthenticator>(loop_, options_.greetdSocket, options_.session);
    greetd_ = greetd.get();
    authenticator_ = std::move(greetd);
  } else {
    authenticator_ =
        std::make_unique<auth::PamAuthenticator>(loop_, auth::kPamService, auth::currentUser());
  }
  setupActive_ = options_.setup;
  subscriptions_.push_back(services_.login.changed().connect([this] {
    const auto& state = services_.login.state();
    // The polkit agent of the session, once logind names it.
    if (!options_.greeter && !authorization_ && state && !state->session.empty()) {
      authorization_ = std::make_unique<services::Authorization>(loop_, state->session);
      subscriptions_.push_back(
          authorization_->changed().connect([this] { authorizationChanged_.emit(); }));
      authorizationChanged_.emit();
    }
  }));
  // Settings writes the file from a process of its own. A new lock timeout applies at once.
  services_.preferences.watch();
  subscriptions_.push_back(services_.preferences.changed().connect([this] {
    if (shell_) {
      restartIdle();
    }
  }));
  if (!options_.greeter) {
    connectSession();
  }
}

Core::~Core() {
  // Nothing may call back into a presentation that has gone.
  subscriptions_.clear();
  shell_ = nullptr;
}

void Core::connectSession() {
  services_.login.delaySleep();
  subscriptions_.push_back(services_.login.lockRequested().connect([this] {
    if (!locked()) {
      execute(machine_.lockAndBlank());
    }
  }));
  subscriptions_.push_back(services_.login.sleepRequested().connect([this] {
    execute(machine_.lockAndBlank());
    // The display is off, so nothing private shows as the system wakes.
    sleepTimer_ = loop_.after(100ms, [this] { services_.login.releaseSleepDelay(); });
  }));
}

std::string Core::lockUser() const {
  return options_.greeter ? setup::firstRegularUser() : auth::currentUser();
}

void Core::start() {
  if (options_.greeter && !setupActive_) {
    execute(machine_.start(true));
  }
  restartIdle();
}

void Core::lock() { execute(machine_.lockSignal()); }

void Core::submitPassword(auth::Secret password, std::string user) {
  entered_ = std::move(password);
  enteredUser_ = std::move(user);
  execute(machine_.submit());
  // Not kept when the machine did not ask for the check.
  entered_.reset();
}

void Core::userActivity() { restartIdle(); }

void Core::touchActivity() {
  if (g_get_monotonic_time() - idleArmed_ > kTouchInterval) {
    restartIdle();
  }
}

void Core::powerKey(bool pressed) {
  if (pressed) {
    longPressed_ = false;
    longPress_ = loop_.after(kLongPress, [this] {
      longPressed_ = true;
      if (!displayOn_) {
        setDisplay(true);
      }
      if (shell_) {
        shell_->showPowerMenu();
      }
    });
    return;
  }
  longPress_.reset();
  if (longPressed_) {
    return;
  }
  if (setupActive_) {
    setDisplay(!displayOn_);
  } else {
    execute(machine_.lockSignal());
  }
}

void Core::suspend(services::Completion done) {
  if (!locked()) {
    execute(machine_.lockAndBlank());
  }
  services_.login.suspend(std::move(done));
}

void Core::restart(services::Completion done) { services_.login.restart(std::move(done)); }

void Core::powerOff(services::Completion done) { services_.login.powerOff(std::move(done)); }

void Core::logOut() {
  // The session ends with this process, and greetd shows the lock screen.
  loop_.quit();
}

void Core::completeSetup(std::string user, auth::Secret password) {
  greetd_->setUser(std::move(user));
  authenticator_->authenticate(std::move(password), [this](auth::Verdict verdict) {
    if (verdict == auth::Verdict::Success) {
      startSession();
      return;
    }
    // The account exists now, so the login screen takes over.
    setupActive_ = false;
    execute(machine_.start(true));
    if (shell_) {
      shell_->showMessage("Sign in to continue");
    }
  });
}

void Core::startSession() {
  greetd_->start([this](auth::Verdict verdict) {
    if (verdict == auth::Verdict::Success) {
      // greetd starts the session once the login screen ends.
      loop_.quit();
      return;
    }
    setupActive_ = false;
    execute(machine_.start(true));
    if (shell_) {
      shell_->showMessage("Could not start the session");
    }
  });
}

void Core::execute(const auth::LockMachine::Commands& commands) {
  for (const auth::Command& command : commands) {
    switch (command.type) {
      case auth::CommandType::Mark:
      case auth::CommandType::Unmark:
      case auth::CommandType::RetryLater:
        // The compositor holds the lock itself: if it ends, so does the session,
        // and greetd asks for the password again.
        break;
      case auth::CommandType::Lock:
        shell_->showLock();
        execute(machine_.lockConfirmed());
        break;
      case auth::CommandType::Unlock:
        if (greetd_) {
          startSession();
        } else {
          shell_->hideLock();
          restartIdle();
        }
        break;
      case auth::CommandType::Blank:
        setDisplay(false);
        break;
      case auth::CommandType::Wake:
        setDisplay(true);
        break;
      case auth::CommandType::Authenticate: {
        if (!entered_) {
          break;
        }
        if (greetd_) {
          greetd_->setUser(enteredUser_);
        }
        auth::Secret secret = std::move(*entered_);
        entered_.reset();
        shell_->setLockBusy(true);
        authenticator_->authenticate(std::move(secret),
                                     [this, attempt = command.attempt](auth::Verdict verdict) {
                                       shell_->setLockBusy(false);
                                       execute(machine_.authenticated(attempt, verdict));
                                       // A session of a dropped attempt never starts.
                                       if (greetd_ && locked()) {
                                         greetd_->cancel();
                                       }
                                     });
        break;
      }
      case auth::CommandType::ShowRejected:
        shell_->showLockMessage("Wrong password. Try again.");
        break;
      case auth::CommandType::ShowError:
        shell_->showLockMessage("Could not check the password");
        break;
    }
  }
}

void Core::setDisplay(bool on) {
  displayOn_ = on;
  machine_.displayChanged(on);
  if (!on) {
    idle_.reset();
  }
  shell_->setDisplayOn(on);
  if (on) {
    restartIdle();
  }
}

void Core::restartIdle() {
  idleArmed_ = g_get_monotonic_time();
  if (!displayOn_) {
    idle_.reset();
    return;
  }
  idle_ = loop_.after(std::chrono::seconds(services_.preferences.state().lockSeconds), [this] {
    if (shell_->idleInhibited() && !locked()) {
      restartIdle();
    } else if (setupActive_) {
      setDisplay(false);
    } else {
      execute(machine_.lockAndBlank());
    }
  });
}

}  // namespace veyrune::core
