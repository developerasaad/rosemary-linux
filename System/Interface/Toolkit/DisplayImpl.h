// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The state of the connection and of its surfaces, shared by Display.cpp (the
// connection and the seat) and Surface.cpp (the surfaces and drawing). Internal
// to the toolkit.
#pragma once

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <glib.h>
#include <wayland-client.h>
#include <wayland-egl.h>
#include <xkbcommon/xkbcommon.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/Display.h"
#include "Interface/Toolkit/Drag.h"
#include "Interface/Toolkit/Surface.h"
#include "ext-session-lock-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "include/core/SkRefCnt.h"
#include "include/gpu/ganesh/GrDirectContext.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "veyrune-safe-area-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "xdg-activation-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
// Its requests name a parameter "namespace". Clang reports the macro that hides a
// keyword, and only for this define.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wkeyword-macro"
#define namespace namespace_
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace
#pragma clang diagnostic pop

namespace veyrune::toolkit {

// A read of an offer in progress: the pipe's read end and what has arrived.
struct Transfer {
  Transfer() = default;
  Transfer(const Transfer&) = delete;
  Transfer& operator=(const Transfer&) = delete;
  ~Transfer();
  int fd = -1;
  guint source = 0;
  std::string text;
  std::function<void(std::string)> done;
};

// The image in a shared memory buffer, or null. The caller destroys it.
wl_buffer* shmBuffer(wl_shm* shm, const sk_sp<SkImage>& image);

struct Surface::Impl final : SceneOutput {
  enum class Role { Window, Layer, Lock };

  Impl(Display::Impl& owner, Role kind);
  ~Impl() override;

  // Creates the wl_surface and its role; drawing follows the first configure.
  bool create();
  void destroyRole();
  void configured();
  void schedule();
  void draw();
  void failed(const char* what);
  void releaseEgl();
  void applySize();
  void applyInputArea();
  int pixels(int logical) const;

  void damage(const SkIRect&) override;
  void requestFrame() override;
  void setTextInput(const std::optional<TextInputState>& state) override;
  void copy(const std::string& text) override;
  void paste(std::function<void(std::string)> done) override;
  void startDrag(int touch, DragContent content) override;
  void dragAnswerChanged(DragAction answer) override;

  Display::Impl& display;
  Role role;
  std::unique_ptr<Scene> scene;

  wl_surface* surface = nullptr;
  wp_viewport* viewport = nullptr;
  wp_fractional_scale_v1* fractional = nullptr;
  xdg_surface* shellSurface = nullptr;
  xdg_toplevel* toplevel = nullptr;
  veyrune_safe_area_v1* safeArea = nullptr;
  zwlr_layer_surface_v1* layerSurface = nullptr;
  ext_session_lock_surface_v1* lockSurface = nullptr;
  ext_session_lock_v1* lock = nullptr;  // that the lock surface belongs to
  wl_egl_window* native = nullptr;
  EGLSurface eglSurface = EGL_NO_SURFACE;
  wl_callback* frameCallback = nullptr;

  std::string appId;
  std::string title;
  LayerOptions layerOptions;
  std::optional<std::vector<SkIRect>> inputArea;

  SkISize size = SkISize::Make(360, 640);
  SkISize pending = SkISize::MakeEmpty();
  Insets pendingInsets;  // applied with the next configure
  Insets insets;
  float scale = 1;
  bool isConfigured = false;
  bool dirty = true;
  bool frameRequested = false;
  bool drawn = false;
  bool held = false;  // nothing new is shown
  foundation::Source drawTimer;

  std::optional<TextInputState> textState;
  std::function<void()> textChanged;
  std::function<void()> closed;
  std::function<void(float)> scaled;
  std::function<void()> configuredOnce;
  std::function<void()> firstFrame;
  std::function<void(const Insets&)> insetsChanged;
  // An activation token being asked for.
  xdg_activation_token_v1* token = nullptr;
  std::function<void(const std::string&)> tokenDone;
};

struct Display::Impl {
  struct Source {
    GSource base;
    Impl* impl;
    gpointer tag;
    bool reading;
  };
  struct Finger {
    int id = 0;
    Surface::Impl* surface = nullptr;
    SkPoint at = {0, 0};
    std::uint32_t serial = 0;  // of its touch down
  };

  // What an offer announced.
  struct Offer {
    std::vector<std::string> types;
    std::uint32_t sourceActions = 0;  // of a drag
    std::uint32_t action = 0;         // of a drag, as the compositor chose
  };

  // A drag over one of the surfaces, or dropped there and awaiting its data.
  struct Incoming {
    wl_data_offer* offer = nullptr;
    Surface::Impl* surface = nullptr;  // null once it has gone
    std::uint32_t serial = 0;
    SkPoint at = {0, 0};
    Drag drag;
    DragAction answer = DragAction::None;
    std::unique_ptr<Transfer> reading;
  };

  // A drag that a surface of this client started.
  struct Outgoing {
    Outgoing() = default;
    Outgoing(const Outgoing&) = delete;
    Outgoing& operator=(const Outgoing&) = delete;
    ~Outgoing();
    wl_data_source* source = nullptr;
    wl_surface* icon = nullptr;
    wp_viewport* viewport = nullptr;
    wl_buffer* buffer = nullptr;
    std::map<std::string, std::string> formats;
    std::function<void()> ended;
  };

  Impl(foundation::MainLoop& mainLoop, Display::Options given);
  ~Impl();

  foundation::Result<void> initialize();
  void attachSource();
  void bindGlobal(std::uint32_t name, std::string_view interface, std::uint32_t version);
  void addSeatDevices(std::uint32_t capabilities);
  Surface::Impl* find(wl_surface* surface) const;
  void forget(Surface::Impl& surface);
  void send(TouchPhase phase, const Finger& finger, std::uint32_t time);
  void key(std::uint32_t code, bool down, bool repeated);
  void repeat(std::uint32_t code, std::chrono::milliseconds delay);
  void sendTextState();

  bool makeCurrent(EGLSurface surface);
  bool createContext();
  // The GPU was reset: a new context for every surface.
  void recover();

  foundation::MainLoop& loop;
  Display::Options options;

  wl_display* display = nullptr;
  wl_registry* registry = nullptr;
  wl_compositor* compositor = nullptr;
  wl_shm* shm = nullptr;
  wl_output* output = nullptr;
  xdg_wm_base* shell = nullptr;
  zwlr_layer_shell_v1* layerShell = nullptr;
  veyrune_safe_area_manager_v1* safeAreas = nullptr;
  ext_session_lock_manager_v1* lockManager = nullptr;
  xdg_activation_v1* activation = nullptr;
  wp_viewporter* viewporter = nullptr;
  wp_fractional_scale_manager_v1* scaleManager = nullptr;
  zwp_text_input_manager_v3* textManager = nullptr;
  zwp_text_input_v3* textInput = nullptr;
  wl_seat* seat = nullptr;
  wl_touch* touch = nullptr;
  wl_pointer* pointer = nullptr;
  wl_keyboard* keyboard = nullptr;
  wl_data_device_manager* dataManager = nullptr;
  wl_data_device* dataDevice = nullptr;
  wl_data_source* dataSource = nullptr;

  wl_data_offer* selection = nullptr;
  GSource* source = nullptr;

  EGLDisplay egl = EGL_NO_DISPLAY;
  EGLContext context = EGL_NO_CONTEXT;
  EGLConfig config = nullptr;
  sk_sp<GrDirectContext> skia;

  std::set<Surface::Impl*> surfaces;
  std::vector<Finger> fingers;
  Surface::Impl* pointerSurface = nullptr;
  Surface::Impl* keyboardSurface = nullptr;
  Surface::Impl* textSurface = nullptr;
  std::optional<SkPoint> pressed;  // where the pointer's button is down
  std::uint32_t pressSerial = 0;   // of that press
  SkPoint pointerAt = {0, 0};
  std::uint32_t serial = 0;

  xkb_context* xkb = nullptr;
  xkb_keymap* keymap = nullptr;
  xkb_state* keys = nullptr;
  std::int32_t repeatRate = 25;
  std::int32_t repeatDelay = 500;
  foundation::Source repeatTimer;
  std::uint32_t repeatingKey = 0;

  graphics::TextInputUpdate textUpdate;
  std::map<std::string, std::string> clipboard;  // what this client offers
  // Each offer not yet chosen as the selection, and those of drags.
  std::map<wl_data_offer*, Offer> offers;
  std::vector<std::string> selectionTypes;
  std::function<void()> selectionChanged;
  void offer(std::map<std::string, std::string> formats);
  void read(const std::string& type, std::function<void(std::string)> done);
  // Calls done with what the offer has in this type; empty if it cannot be read.
  std::unique_ptr<Transfer> receive(wl_data_offer* from, const std::string& type,
                                    std::function<void(std::string)> done);
  std::unique_ptr<Transfer> transfer;

  // Drags onto the surfaces.
  void dragEntered(std::uint32_t serial, wl_surface* surface, SkPoint at, wl_data_offer* offered);
  void dragMoved(SkPoint at);
  void dragLeft();
  void dragDropped();
  // Tells the source what the view under the drag would do.
  void reply(DragAction answer);
  void deliver();
  void destroyOffer(wl_data_offer* offered);
  std::unique_ptr<Incoming> incoming;
  std::unique_ptr<Incoming> dropping;

  // Drags from the surfaces.
  void startDrag(Surface::Impl& origin, int pointId, DragContent content);
  void endDrag();
  std::unique_ptr<Outgoing> outgoing;
};

}  // namespace veyrune::toolkit
