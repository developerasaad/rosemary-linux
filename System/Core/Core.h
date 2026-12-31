// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The system's core: the composition root of the services and the one owner of
// the system lifecycle. It starts the services, decides when the system is
// locked, unlocked, blanked or shut down, and checks passwords. It draws nothing:
// the graphical presentation asks it for changes and shows the state it reports
// through Shell.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Completion.h"
#include "Foundation/MainLoop.h"
#include "Foundation/Signal.h"
#include "Services/Applications/Applications.h"
#include "Services/Audio/Audio.h"
#include "Services/Authentication/Authorization.h"
#include "Services/Authentication/Greetd.h"
#include "Services/Authentication/LockMachine.h"
#include "Services/Authentication/Pam.h"
#include "Services/Authentication/Password.h"
#include "Services/Configuration/Preferences.h"
#include "Services/Configuration/SystemSettings.h"
#include "Services/Display/Display.h"
#include "Services/Network/Bluetooth.h"
#include "Services/Network/Network.h"
#include "Services/Notifications/Notifications.h"
#include "Services/Power/Login.h"
#include "Services/Power/Power.h"

namespace veyrune::core {

// Every service of the system. Each object is the one owner of its capability;
// the presentation reads and changes them through these references only.
struct Services {
  explicit Services(foundation::MainLoop& loop);

  services::Applications applications;
  services::Network network;
  services::Audio audio;
  services::Power power;
  services::Display backlight;
  services::Bluetooth bluetooth;
  services::Login login;
  services::Notifications notifications;
  services::SystemSettings system;
  services::Preferences preferences;
  auth::PasswordChange password;
};

// What the core needs from the graphical presentation. Only the core calls it.
class Shell {
 public:
  // The lock screen comes up over the session, or goes away.
  virtual void showLock() = 0;
  virtual void hideLock() = 0;
  // The lock screen shows that a check runs, or what the last check reported.
  virtual void setLockBusy(bool busy) = 0;
  virtual void showLockMessage(const std::string& message) = 0;
  // The display is turned on or off; the lock screen is concealed when it goes off.
  virtual void setDisplayOn(bool on) = 0;
  // Whether an application keeps the display awake.
  virtual bool idleInhibited() const = 0;
  // A long press of the power key asks for the power menu.
  virtual void showPowerMenu() = 0;
  // A short message over the screen.
  virtual void showMessage(const std::string& message) = 0;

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

  // The presentation that shows the state. It must be attached before start().
  void attach(Shell& shell) { shell_ = &shell; }

  // Starts the lifecycle: the lock of the login screen, or the idle timer of a session.
  void start();

  Services& services() { return services_; }
  bool greeter() const { return options_.greeter; }
  bool setupActive() const { return setupActive_; }
  // The account that the lock screen signs in: the first regular user at the
  // login screen, otherwise the user of the session.
  std::string lockUser() const;

  bool locked() const { return machine_.phase() != auth::LockPhase::Unlocked; }
  bool displayOn() const { return displayOn_; }

  // The polkit agent of the session, once logind names the session. Null before.
  services::Authorization* authorization() { return authorization_.get(); }
  // Changes of the polkit requests.
  services::Signal& authorizationChanged() { return authorizationChanged_; }

  // Requests from the user, through the presentation.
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

 private:
  void execute(const auth::LockMachine::Commands& commands);
  // The login screen's: has greetd start the authenticated session, and ends.
  void startSession();
  void setDisplay(bool on);
  void restartIdle();
  void connectSession();

  foundation::MainLoop& loop_;
  Options options_;
  Services services_;
  Shell* shell_ = nullptr;

  // The machine decides what the lock does; the authenticator alone can unlock.
  auth::LockMachine machine_;
  std::unique_ptr<auth::Authenticator> authenticator_;
  auth::GreetdAuthenticator* greetd_ = nullptr;
  std::optional<auth::Secret> entered_;
  std::string enteredUser_;
  bool setupActive_ = false;

  bool displayOn_ = true;
  foundation::Source idle_;
  std::int64_t idleArmed_ = 0;
  foundation::Source longPress_;
  bool longPressed_ = false;
  foundation::Source sleepTimer_;

  std::unique_ptr<services::Authorization> authorization_;
  services::Signal authorizationChanged_;
  std::vector<services::Subscription> subscriptions_;
};

}  // namespace veyrune::core
