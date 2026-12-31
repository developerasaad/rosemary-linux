// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The system's core: the one owner of the session's lifecycle. It decides when
// the system is locked, unlocked, blanked, suspended or shut down, and checks
// passwords. It draws nothing: it runs in the compositor's process, which
// enforces what it decides and relays it to the interface through Shell. The
// system's services belong to the interface; the core holds only those that the
// lifecycle needs.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Completion.h"
#include "Foundation/MainLoop.h"
#include "Foundation/Signal.h"
#include "Services/Authentication/Greetd.h"
#include "Services/Authentication/LockMachine.h"
#include "Services/Authentication/Pam.h"
#include "Services/Configuration/Preferences.h"
#include "Services/Power/Login.h"

namespace veyrune::core {

// What the core needs from the compositor and its interface. Only the core calls
// it.
class Shell {
 public:
  // Locks the screen at once, or ends the lock after an authentication. The
  // compositor reports the lock shown with lockPresented().
  virtual void showLock() = 0;
  virtual void hideLock() = 0;
  // The lock screen shows that a check runs, or what the last check reported.
  virtual void setLockBusy(bool busy) = 0;
  virtual void showLockMessage(const std::string& message) = 0;
  virtual void setDisplayOn(bool on) = 0;
  // Whether an application keeps the display awake.
  virtual bool idleInhibited() const = 0;
  // A long press of the power key asks for the power menu.
  virtual void showPowerMenu() = 0;
  // A short message over the screen.
  virtual void showMessage(const std::string& message) = 0;
  // Asks every application to close and calls done once they have.
  virtual void closeApplications(std::function<void()> done) = 0;
  // The first run setup is over without a session: show the login screen.
  virtual void setupEnded() = 0;

 protected:
  ~Shell() = default;
};

class Core {
 public:
  struct Options {
    // The login screen that greetd runs, instead of a user's session.
    bool greeter = false;
    // The system has no account yet, so the setup assistant runs first.
    bool setup = false;
    std::string greetdSocket;
    auth::SessionCommand session;
  };

  Core(foundation::MainLoop& loop, Options options);
  ~Core();
  Core(const Core&) = delete;
  Core& operator=(const Core&) = delete;

  // What shows the state. It must be attached before start(), and detached with
  // nullptr before it is destroyed.
  void attach(Shell* shell) { shell_ = shell; }
  // Starts the lifecycle: the lock of the login screen, or the idle timer of a
  // session.
  void start();

  bool greeter() const { return options_.greeter; }
  bool setupActive() const { return setupActive_; }
  // The account that the lock screen signs in: the first regular user at the
  // login screen, otherwise the user of the session.
  std::string lockUser() const;
  bool locked() const { return machine_.phase() != auth::LockPhase::Unlocked; }
  bool displayOn() const { return displayOn_; }

  // Requests from the user, through the interface.
  void lock();
  void submitPassword(auth::Secret password, std::string user);
  // Any key or pointer press restarts the idle timer. A touch restarts it only
  // now and then, so that dragging does not keep the timer busy.
  void userActivity();
  void touchActivity();
  // The power key, pressed or released.
  void powerKey(bool pressed);
  void suspend(services::Completion done);
  void restart(services::Completion done);
  void powerOff(services::Completion done);
  void logOut();
  // The setup assistant created the account: sign in with it to continue.
  void completeSetup(std::string user, auth::Secret password);
  // The compositor shows the lock and nothing else.
  void lockPresented();

 private:
  void execute(const auth::LockMachine::Commands& commands);
  // The login screen's: has greetd start the authenticated session, and ends.
  void startSession();
  void setDisplay(bool on);
  void restartIdle();
  void connectSession();
  void releaseSleepDelay();

  foundation::MainLoop& loop_;
  Options options_;
  services::Login login_;
  services::Preferences preferences_;
  Shell* shell_ = nullptr;
  // The machine decides what the lock does; the authenticator alone can unlock.
  auth::LockMachine machine_;
  std::unique_ptr<auth::Authenticator> authenticator_;
  auth::GreetdAuthenticator* greetd_ = nullptr;
  std::optional<auth::Secret> entered_;
  std::string enteredUser_;
  bool setupActive_ = false;
  bool displayOn_ = true;
  // logind waits to suspend until the screen is locked and off.
  bool sleeping_ = false;
  foundation::Source idle_;
  std::int64_t idleArmed_ = 0;
  foundation::Source longPress_;
  bool longPressed_ = false;
  std::vector<services::Subscription> subscriptions_;
};

}  // namespace veyrune::core
