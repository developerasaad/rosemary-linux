// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The compositor's side of the graphical interface: it starts the interface over
// a socket of its own, starts it again when it ends, shows the privileged
// globals to that client alone, and speaks veyrune_interface_v1 with it. Trust
// follows from the connection that the compositor made, never from anything a
// client says about itself. Internal to the compositor.
#pragma once

#include <wayland-server-core.h>

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Foundation/UniqueFd.h"
#include "Graphics/Compositor/BackPanel.h"
#include "Graphics/Compositor/Compositor.h"
#include "include/core/SkRect.h"

struct wlr_buffer;

namespace veyrune::graphics {

// What the interface asks of the compositor.
class InterfaceHandler {
 public:
  virtual ~InterfaceHandler() = default;
  // The interface bound the channel: send it the whole state.
  virtual void interfaceBound() = 0;
  virtual void activateWindow(std::uint32_t id) = 0;
  virtual void closeWindow(std::uint32_t id) = 0;
  virtual void closeAllWindows() = 0;
  virtual void showHome() = 0;
  // Begins a launch and returns its activation token. launcher is the entry on
  // home that was used, whose tile and icon the window comes from; empty for the
  // application's own.
  virtual std::string beginLaunch(const std::string& appId, const std::string& startupClass,
                                  const std::string& launcher) = 0;
  virtual void abandonLaunch(const std::string& appId) = 0;
  // icon may be null, and is only read during the call.
  virtual void setApplication(const std::string& appId, wlr_buffer* icon, SkIRect tile) = 0;
  // label is only read during the call.
  virtual void setLabel(const std::string& appId, wlr_buffer* label) = 0;
  virtual void setSplashColor(std::uint32_t argb) = 0;
  virtual void setGestureColors(const BackPanel::Colors& colors) = 0;
  virtual void setRecentsArea(SkIRect area) = 0;
  virtual void submitPassword(std::string user, foundation::UniqueFd password) = 0;
  virtual void completeSetup(std::string user, foundation::UniqueFd password) = 0;
  virtual void interfaceDrawn() = 0;
  // The next buffer of home shows the icons as of this serial.
  virtual void acknowledgeIcons(std::uint32_t serial) = 0;
  virtual void setBackdrop(float strength) = 0;
  virtual void dismissKeyboard() = 0;
  virtual void setTakesBack(bool takes) = 0;
  // files holds x-special/gnome-copied-files text.
  virtual void setClipboard(foundation::UniqueFd files) = 0;
  virtual void clearClipboard(std::uint32_t generation) = 0;
  virtual CompositorDelegate& delegate() = 0;
  // The interface ended too often to be started again.
  virtual void interfaceEnded() = 0;
};

class InterfaceChannel {
 public:
  InterfaceChannel(foundation::MainLoop& loop, wl_display* display, InterfaceHandler& handler,
                   std::vector<std::string> command, bool testHooks);
  ~InterfaceChannel();
  InterfaceChannel(const InterfaceChannel&) = delete;
  InterfaceChannel& operator=(const InterfaceChannel&) = delete;

  // environment holds NAME=value additions for the interface and its children.
  void start(std::vector<std::string> environment);
  bool isInterface(const wl_client* client) const { return client && client == client_; }

  void sendMode(SessionMode mode, const std::string& user);
  void sendLocked(bool locked);
  void sendDisplay(bool on);
  void sendAuthentication(bool busy, const std::string& message);
  void sendWindow(std::uint32_t id, const std::string& appId, const std::string& title,
                  std::uint32_t state);
  void sendWindowClosed(std::uint32_t id);
  void sendFront(std::uint32_t front);
  void sendLaunchFailed(const std::string& appId);
  void sendVolumeKey(int direction);
  void sendPowerMenu();
  void sendBack();
  void sendMessage(const std::string& message);
  void sendControl(const std::string& line);
  void sendReady();
  void sendRedraw();
  void sendTileIcon(const std::string& appId, bool hidden, std::uint32_t serial);
  // Tone values of the protocol.
  void sendBarTone(std::uint32_t top, std::uint32_t bottom);
  void sendOverview(float hint, float shown);
  void sendBehind(float amount);
  void sendClipboard(std::uint32_t generation, const std::string& files);

 private:
  struct Requests;
  static bool filter(const wl_client* client, const wl_global* global, void* data);
  static void bind(wl_client* client, void* data, std::uint32_t version, std::uint32_t id);
  void spawn();
  void ended(int status);

  foundation::MainLoop& loop_;
  wl_display* display_;
  InterfaceHandler& handler_;
  std::vector<std::string> command_;
  std::vector<std::string> environment_;
  bool testHooks_;
  wl_global* global_ = nullptr;
  wl_client* client_ = nullptr;
  wl_resource* resource_ = nullptr;
  struct ClientDestroy {
    wl_listener listener;
    InterfaceChannel* owner;
  };
  ClientDestroy clientDestroy_{};
  int pid_ = 0;
  foundation::Source watch_;
  foundation::Source restart_;
  // When the interface ended recently, to stop restarting one that cannot run.
  std::deque<std::int64_t> exits_;
};

}  // namespace veyrune::graphics
