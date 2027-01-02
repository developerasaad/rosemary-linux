// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The interface's side of veyrune_interface_v1: the compositor's state as the
// interface knows it, and its requests. The window list is the compositor's
// registry, mirrored; nothing here decides about windows.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "Graphics/SessionMode.h"
#include "Interface/Toolkit/Display.h"
#include "Interface/Toolkit/Theme/Appearance.h"
#include "Services/Authentication/Secret.h"
#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"

struct veyrune_interface_v1;
struct wl_registry;

namespace veyrune::interface {

// What the compositor has in front, as veyrune_interface_v1 numbers it.
enum class Front : std::uint32_t { Home = 0, Application = 1, Recents = 2 };

struct ApplicationWindow {
  std::uint32_t id = 0;
  std::string appId;
  std::string title;
  bool active = false;
  bool minimized = false;
};

class CompositorLink {
 public:
  // What the compositor reports. Unset members are ignored.
  struct Events {
    std::function<void(graphics::SessionMode, std::string user)> mode;
    std::function<void(bool)> locked;
    std::function<void(bool on)> display;
    std::function<void(bool busy, std::string message)> authentication;
    std::function<void()> windows;
    std::function<void(Front)> front;
    std::function<void(std::string appId)> launchFailed;
    std::function<void(int direction)> volumeKey;
    std::function<void()> powerMenu;
    std::function<void()> back;
    std::function<void(std::string)> message;
    std::function<void(std::string)> control;
    std::function<void()> redraw;
    std::function<void()> ready;
    // Home is to leave out the icon of this name, or to draw it again.
    std::function<void(std::string appId, bool hidden, std::uint32_t serial)> tileIcon;
    // What lies behind the system bars over the window in front.
    std::function<void(toolkit::BarTone top, toolkit::BarTone bottom)> barTone;
    // How far a swipe from home has come, and how much of recents shows.
    std::function<void(float hint, float shown)> overview;
    // How far home has gone back behind a window.
    std::function<void(float amount)> behind;
    // The files on the clipboard, as x-special/gnome-copied-files; empty without.
    std::function<void(std::uint32_t generation, std::string files)> filesClipboard;
  };

  CompositorLink() = default;
  ~CompositorLink();
  CompositorLink(const CompositorLink&) = delete;
  CompositorLink& operator=(const CompositorLink&) = delete;

  // Before connecting the display, so that it sees the global.
  toolkit::Display::Binder binder();
  // False when the compositor did not offer the channel.
  bool bound() const { return link_ != nullptr; }
  void listen(Events events) { events_ = std::move(events); }

  // The most recently used last.
  const std::vector<ApplicationWindow>& windows() const { return windows_; }
  const ApplicationWindow* findApplication(std::string_view appId) const;

  void activate(std::uint32_t id);
  void close(std::uint32_t id);
  void closeAll();
  void home();
  // token receives the activation token; an empty appId begins no launch.
  // launcher is the entry on home that was used, whose tile the window comes
  // from, where that is not the application's own.
  void getToken(const std::string& appId, const std::string& startupClass,
                const std::string& launcher, std::function<void(std::string)> token);
  void launchFailed(const std::string& appId);
  // icon is read at once; tile is empty when home shows none.
  void setApplication(toolkit::Display& display, const std::string& appId,
                      const sk_sp<SkImage>& icon, const SkIRect& tile);
  // The application's name, drawn at the display's scale, for recents.
  void setLabel(toolkit::Display& display, const std::string& appId, const sk_sp<SkImage>& label);
  void setTheme(std::uint32_t splashColor);
  // The colours of the back gesture's indicator, at rest and armed.
  void setGestureColors(std::uint32_t surface, std::uint32_t onSurface, std::uint32_t accent,
                        std::uint32_t onAccent);
  void setRecentsArea(const SkIRect& area);
  void submitPassword(const std::string& user, const auth::Secret& password);
  void completeSetup(const std::string& user, const auth::Secret& password);
  void lock();
  void suspend();
  void restart();
  void powerOff();
  void logOut();
  void drawn();
  // The next buffer of home shows the icons as of this serial.
  void acknowledgeIcons(std::uint32_t serial);
  // How far the compositor blurs what lies behind the overlay, from 0 to 1.
  void setBackdrop(float strength);
  // Hides the keyboard of the application in front until its field is tapped.
  void dismissKeyboard();
  // Whether something is up that Back closes, without being modal.
  void setTakesBack(bool takes);
  // Puts x-special/gnome-copied-files text on the clipboard.
  void setClipboard(const std::string& files);
  void clearClipboard(std::uint32_t generation);

 private:
  struct Listener;
  void sendSecret(const std::string& user, const auth::Secret& password, bool setup);

  veyrune_interface_v1* link_ = nullptr;
  Events events_;
  std::vector<ApplicationWindow> windows_;
  std::uint32_t serial_ = 0;
  float backdrop_ = 0;
  bool takesBack_ = false;  // as last sent
  std::map<std::uint32_t, std::function<void(std::string)>> tokens_;
};

}  // namespace veyrune::interface
