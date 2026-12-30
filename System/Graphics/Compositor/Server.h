// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The state of the compositor, shared by its source files. Internal.
#pragma once

#include <array>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "Graphics/Compositor/Compositor.h"
#include "Graphics/Compositor/LayerRenderer.h"
#include "Graphics/Compositor/Listener.h"
#include "Graphics/Compositor/Wlroots.h"
#include "include/core/SkRegion.h"

namespace veyrune::graphics {

class SceneLayer;
struct Toplevel;
struct Popup;
struct OutputState;
struct KeyboardDevice;
struct TextInput;

// Where a touch point started, which it keeps until it is lifted.
struct TouchPoint {
  SceneLayer* layer = nullptr;
  bool client = false;
  // Of the client surface, in the output.
  double originX = 0;
  double originY = 0;
  // The last position in the layer, which a release repeats.
  SkPoint last = {0, 0};
};

struct Compositor::Impl {
  Impl(foundation::MainLoop& mainLoop, CompositorDelegate& owner);
  ~Impl();

  foundation::Result<void> initialize(Options options);
  foundation::Result<void> start();

  // Compositor.cpp: outputs and layers.
  void addOutput(wlr_output* output);
  void renderFrame();
  void renderLayer(SceneLayer& layer);
  void scheduleFrame();
  SkISize logicalSize() const;

  // Windows.cpp: application windows.
  void initializeWindows();
  void addToplevel(wlr_xdg_toplevel* toplevel);
  void addPopup(wlr_xdg_popup* popup);
  void initializeX11();
  void addX11(wlr_xwayland_surface* window);
  void place(Toplevel& toplevel);
  void placeAll();
  void focusToplevel(Toplevel* toplevel);
  void updateWindowVisibility();
  Toplevel* activeToplevel() const;
  Toplevel* find(std::uint64_t id) const;
  void changedWindows();

  // Seat.cpp: input, text input and the clipboard.
  void initializeSeat();
  void addInput(wlr_input_device* device);
  void keyboardKey(KeyboardDevice& keyboard, const wlr_keyboard_key_event& event);
  void touchDown(int id, double x, double y, std::uint32_t time);
  void touchMotion(int id, double x, double y, std::uint32_t time);
  void touchUp(int id, std::uint32_t time, bool cancelled);
  void cancelTouches(const SceneLayer* layer);  // all of them for null
  void pointerMoved(std::uint32_t time);
  void addTextInput(wlr_text_input_v3* input);
  void updateTextInputFocus();
  wlr_text_input_v3* activeTextInput() const;
  void type(const KeyEvent& event);

  foundation::MainLoop& loop;
  CompositorDelegate& delegate;

  wl_display* display = nullptr;
  wl_event_loop* eventLoop = nullptr;
  GSource* source = nullptr;
  wlr_backend* backend = nullptr;
  wlr_session* session = nullptr;
  wlr_renderer* renderer = nullptr;
  wlr_allocator* allocator = nullptr;
  wlr_scene* scene = nullptr;
  wlr_scene_output_layout* sceneLayout = nullptr;
  wlr_output_layout* outputLayout = nullptr;
  std::array<wlr_scene_tree*, 4> bands{};  // indexed by Band
  wlr_scene_tree* applications = nullptr;  // between Screen and Bars
  std::unique_ptr<LayerRenderer> layerRenderer;
  std::unique_ptr<OutputState> output;
  std::vector<SceneLayer*> layers;
  std::string socket;
  float scale = 1;
  bool displayOn = true;
  bool locked = false;
  foundation::Source animationTimer;

  wlr_compositor* waylandCompositor = nullptr;
  wlr_xwayland* xwayland = nullptr;
  wlr_xdg_shell* xdgShell = nullptr;
  wlr_xdg_decoration_manager_v1* decorations = nullptr;
  wlr_xdg_activation_v1* activation = nullptr;
  wlr_idle_inhibit_manager_v1* idleInhibit = nullptr;
  int inhibitors = 0;
  std::vector<std::unique_ptr<Toplevel>> toplevels;  // the most recently used last
  std::vector<std::unique_ptr<Popup>> popups;
  std::uint64_t lastWindow = 0;
  SkIRect windowArea = SkIRect::MakeEmpty();
  bool windowsVisible = false;
  float windowOffset = 0;
  float windowOpacity = 1;

  wlr_seat* seat = nullptr;
  wlr_cursor* cursor = nullptr;
  wlr_xcursor_manager* cursorImages = nullptr;
  std::vector<std::unique_ptr<KeyboardDevice>> keyboards;
  std::unique_ptr<KeyboardDevice> virtualKeyboard;
  std::map<int, TouchPoint> touches;
  std::set<int> droppedTouches;
  wlr_text_input_manager_v3* textInputs = nullptr;
  std::vector<std::unique_ptr<TextInput>> inputs;
  bool textWanted = false;

  struct Listeners {
    Listener newOutput;
    Listener newInput;
    Listener newToplevel;
    Listener newPopup;
    Listener newDecoration;
    Listener activate;
    Listener newInhibitor;
    Listener cursorMotion;
    Listener cursorMotionAbsolute;
    Listener cursorButton;
    Listener cursorAxis;
    Listener cursorFrame;
    Listener touchDown;
    Listener touchUp;
    Listener touchMotion;
    Listener touchCancel;
    Listener touchFrame;
    Listener setSelection;
    Listener keyboardFocus;
    Listener newTextInput;
    Listener newX11Surface;
  } listeners;
  std::map<wlr_idle_inhibitor_v1*, std::unique_ptr<Listener>> inhibitorEnds;
};

// A layer as a buffer node of the scene graph.
class SceneLayer final : public Layer {
 public:
  SceneLayer(Compositor::Impl& server, wlr_scene_tree* tree, Content& content);
  ~SceneLayer() override;

  void setBounds(const SkIRect& bounds) override;
  SkIRect bounds() const override { return bounds_; }
  void setVisible(bool visible) override;
  bool visible() const override { return visible_; }
  void damage(const SkIRect& local) override;
  void requestFrame() override;

  Content& content() { return content_; }

  Compositor::Impl& server;
  wlr_scene_buffer* node;
  std::unique_ptr<LayerBuffers> buffers;
  SkRegion dirty;  // logical, local
  bool frameRequested = false;

 private:
  Content& content_;
  SkIRect bounds_ = SkIRect::MakeEmpty();
  bool visible_ = false;
};

}  // namespace veyrune::graphics
