// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The state of the compositor, shared by its source files: Compositor.cpp
// (outputs and frames), Layers.cpp (the interface's layer surfaces), Lock.cpp
// (the session lock), Windows.cpp (the window registry), Navigation.cpp (what is
// in front, and the transitions between), Seat.cpp (input and gestures) and
// DragAndDrop.cpp (drags between surfaces).
// Internal.
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Foundation/Animator.h"
#include "Graphics/Compositor/BackPanel.h"
#include "Graphics/Compositor/Clipboard.h"
#include "Graphics/Compositor/Compositor.h"
#include "Graphics/Compositor/Gestures.h"
#include "Graphics/Compositor/InputMethod.h"
#include "Graphics/Compositor/InterfaceChannel.h"
#include "Graphics/Compositor/LayerRenderer.h"
#include "Graphics/Compositor/Listener.h"
#include "Graphics/Compositor/RecentsLayout.h"
#include "Graphics/Compositor/Stage.h"
#include "Graphics/Compositor/Toplevel.h"
#include "Graphics/Compositor/Wlroots.h"
#include "include/core/SkImage.h"
#include "include/core/SkRegion.h"

namespace veyrune::graphics {

// The pointer drives gestures and drags as this touch point.
inline constexpr int kPointerTouch = -1;

class BackdropBlur;
class SceneLayer;
struct OutputState;
struct KeyboardDevice;

// What is in front, as the protocol numbers it.
enum class Front : std::uint32_t { Home = 0, Application = 1, Recents = 2 };

// What the interface told the compositor about an application.
struct Application {
  sk_sp<SkImage> icon;
  sk_sp<SkImage> label;                 // the name, at the display's scale
  SkIRect tile = SkIRect::MakeEmpty();  // on home, when shown
};

// A launch that shows its splash until the application's window is ready.
struct Launch {
  std::string app;
  std::string startupClass;
  std::string source;  // the entry whose tile the splash grows from
  std::string token;
  // The surface that used the token, only ever compared.
  const wlr_surface* surface = nullptr;
  // The clients that had windows before: a new one is the launched application.
  std::set<const wl_client*> known;
  foundation::Source timeout;
  // Of one that the user left: until when its window is still held back.
  std::chrono::steady_clock::time_point until = {};
};

// Whether a window says that it is what was launched.
bool named(const Launch& launch, const Toplevel& window);

// Where a touch point goes, from its start until it is lifted.
struct TouchPoint {
  enum class Owner { Client, Navigation, Recents, Ignored };
  Owner owner = Owner::Ignored;
  // Of the client surface, in the output.
  double originX = 0;
  double originY = 0;
  // To tell a tap from a drag.
  SkPoint start = {0, 0};
  SkPoint last = {0, 0};  // where it is now
  std::uint32_t startTime = 0;
  bool moved = false;
  wl_client* client = nullptr;
  const wlr_surface* surface = nullptr;  // compared, never used
};

// A drag that a client started, while it lasts.
struct DragSession {
  // What it rests on, which brings something after a moment.
  enum class Rest { None, Navigation, Card, Backdrop };
  wlr_drag* handle = nullptr;
  int touch = 0;  // the finger, or the pointer, that drags
  SkPoint at = {0, 0};
  wlr_scene_tree* icon = nullptr;  // goes with the drag's icon
  Rest rest = Rest::None;
  std::uint32_t card = 0;
  foundation::Source timer;
  Listener destroy;
};

// A layer surface of the interface.
struct LayerSurface {
  wlr_layer_surface_v1* handle = nullptr;
  wlr_scene_layer_surface_v1* scene = nullptr;
  Listener commit;
  Listener map;
  Listener unmap;
  Listener destroy;
  Listener popup;
};

struct LockSurface {
  wlr_session_lock_surface_v1* handle = nullptr;
  wlr_scene_tree* tree = nullptr;
  Listener map;
  Listener destroy;
};

// The interface's lock of the session, while it holds one.
struct SessionLock {
  wlr_session_lock_v1* handle = nullptr;
  std::vector<std::unique_ptr<LockSurface>> surfaces;
  bool announced = false;  // "locked" was sent
  Listener newSurface;
  Listener unlock;
  Listener destroy;
};

struct Compositor::Impl final : InterfaceHandler {
  Impl(foundation::MainLoop& mainLoop, CompositorDelegate& owner);
  ~Impl() override;

  // Compositor.cpp: outputs and frames.
  foundation::Result<void> initialize(Options options);
  foundation::Result<void> start();
  void addOutput(wlr_output* output);
  void renderFrame();
  // Replaces the renderer after a GPU reset; clients keep their windows.
  void watchRenderer();
  void recoverRenderer();
  void renderLayer(SceneLayer& layer);
  void scheduleFrame();
  void presented(std::uint32_t commit);
  // Turns the display on with a frame of the present scene in the same commit.
  void enableOutput();
  SkISize logicalSize() const { return size; }
  // Tells a client its scale before its first buffer, so that it draws it once.
  void preferScale(wlr_surface* surface) const;
  // What the interface told of an application, or null past the bound on them.
  Application* applicationFor(const std::string& appId);
  // A small image that the interface drew, or null.
  sk_sp<SkImage> readImage(wlr_buffer* buffer);

  // Layers.cpp.
  void initializeLayers();
  void addLayerSurface(wlr_layer_surface_v1* surface);
  void arrangeLayers();
  LayerSurface* layerOf(wlr_surface* surface) const;
  int navigationHeight() const;

  // Lock.cpp.
  void initializeLock();
  void addLock(wlr_session_lock_v1* lock);
  void addLockSurface(wlr_session_lock_surface_v1* surface);
  void setLocked(bool locked);
  void removeLock();
  wlr_surface* lockSurface() const;

  // Windows.cpp: the window registry.
  void initializeWindows();
  void addToplevel(wlr_xdg_toplevel* toplevel);
  void addPopup(wlr_xdg_popup* popup, wlr_scene_tree* parent);
  void initializeX11();
  void addX11(wlr_xwayland_surface* window);
  void configureNew(Toplevel& window);
  void onMap(Toplevel& window);
  void onUnmap(Toplevel& window);
  void onDestroy(Toplevel& window);
  void reveal(Toplevel& window);
  void checkReveal(Toplevel& window);
  void place(Toplevel& window);
  void placeAll();
  // The whole display, and where a window goes on it: the whole display for one
  // with a safe area, between the system bars for any other.
  SkIRect screenRect() const;
  SkIRect areaOf(const Toplevel& window) const;
  void drawSurfaces(SkCanvas& canvas, wlr_surface* surface) const;
  // SystemBars.cpp: safe areas, the strips of other windows and the bar tones.
  void initializeSystemBars();
  bool addSafeArea(wlr_surface* surface, wl_resource* resource);
  void removeSafeArea(std::uint32_t id, wl_resource* resource);
  void sendSafeArea(const Toplevel& window);
  void updateStrips(Toplevel& window);
  void sampleEdges(Toplevel& window);
  // Samples now, or once the sampling interval has passed.
  void requestSample(Toplevel& window);
  // The window in front, a dialog's parent for the dialog, or null.
  const Toplevel* frontWindow() const;
  void updateBarTones();
  Toplevel* find(std::uint32_t id) const;
  // Managed, mapped windows, the most recently used first.
  std::vector<Toplevel*> recentWindows() const;
  // Those that have a card: without the ones asked to close.
  std::vector<Toplevel*> cardWindows() const;
  // The window's newest dialog, or itself.
  Toplevel& dialogOf(Toplevel& window) const;
  // The newest popup of the window in front, or null.
  wlr_xdg_popup* popupOfActive() const;
  // Closes its menus, which would otherwise keep the keyboard after it is left.
  void dismissPopups();
  void windowsChanged();
  void drawWindow(SkCanvas& canvas, std::uint64_t id, const SkRect& rect, float alpha);
  const Application* application(const std::string& appId) const;
  // The name under which home shows the application's icon, empty for none.
  std::string iconOf(const std::string& appId) const;
  // What lies below the interface's overlay, and whether it changed.
  void drawBelowOverlay(SkCanvas& canvas) const;
  std::uint64_t belowOverlayState() const;
  bool overlayShown() const;

  // Navigation.cpp: what is in front.
  // launcher, where not empty, is the entry whose tile the window comes from.
  void activate(Toplevel& window, bool animate, const std::string& launcher = {});
  // release is the velocity of the finger that let go of the window.
  void goHome(bool animate, std::optional<SkPoint> release = std::nullopt);
  void showRecents(std::optional<SkPoint> release = std::nullopt);
  void setFront(Front front);
  void updateVisibility();
  void updateFocus();
  void finishLaunch(Toplevel& window);
  void endLaunch(bool failed);
  // Whether a launch's splash stands where its window will be.
  bool splashShown() const;
  bool belongsToLaunch(const Toplevel& window) const;
  void closeAnimated(Toplevel& window);
  void requestClose(Toplevel& window);
  SkRect windowRect() const;
  // Of a window in a transition, at the display's width.
  float windowRadius() const;
  Pose fullPose() const;
  Pose tilePose(const std::string& appId) const;
  Pose homePose(const std::string& appId) const;
  SkPoint releaseVelocity() const;
  Pose cardPose(int index) const;
  RecentsLayout recentsLayout() const;
  void layoutRecents(const foundation::Curve& curve);
  void followNavigation();
  // The swipe up from home, towards recents.
  void followFromHome();
  // How far a finger travels up to bring a window down to its card.
  float cardDistance() const;
  // The way from home to recents, and behind windows: see Overview below.
  void animateOverview(float hint, float shown);
  void setOverview(float hint, float shown);
  // Sends home back behind a window, or brings it forward again.
  void recedeHome(bool behind);
  void setBehind(float behind);
  // Advances it to the frame; returns whether it goes on.
  bool advanceOverview(foundation::Time time);
  void sendOverview();
  void showHeldCards();
  void hideHeldCards();
  void finishNavigation(NavigationGesture::Outcome outcome);
  void followSwitch(float travel);
  void switchTo(int index, bool animate);
  void commitSwitch();

  // Seat.cpp: input and gestures.
  void initializeSeat();
  void addInput(wlr_input_device* device);
  void keyboardKey(KeyboardDevice& keyboard, const wlr_keyboard_key_event& event);
  void touchDown(int id, double x, double y, std::uint32_t time);
  void touchMotion(int id, double x, double y, std::uint32_t time);
  void touchUp(int id, std::uint32_t time, bool cancelled);
  void cancelTouches();
  void cancelClientTouch(int id);
  void pointerMoved(std::uint32_t time);
  void back();
  // Whether an overlay of the interface takes the whole screen and the keys.
  bool modalOverlay() const;
  void scheduleHold();
  void forwardTap(int id, SkPoint point, std::uint32_t time);
  void recentsDown(int id, SkPoint point, std::chrono::milliseconds time);
  void recentsMotion(SkPoint point, std::chrono::milliseconds time);
  void recentsUp(SkPoint point, std::chrono::milliseconds time, bool cancelled);

  // DragAndDrop.cpp: drags between surfaces, routed to what is under the finger.
  void initializeDragAndDrop();
  wlr_surface* surfaceAt(double x, double y, double* sx, double* sy) const;
  void dragMotion(double x, double y, std::uint32_t time);
  void focusDrag(std::uint32_t time);
  void refocusDrag();
  void dragRest(SkPoint point);
  void dragRested();
  void dragRelease();
  void cancelDrag();

  // InterfaceHandler.
  void interfaceBound() override;
  void activateWindow(std::uint32_t id) override;
  void closeWindow(std::uint32_t id) override;
  void closeAllWindows() override;
  void showHome() override { goHome(true); }
  std::string beginLaunch(const std::string& appId, const std::string& startupClass,
                          const std::string& launcher) override;
  void abandonLaunch(const std::string& appId) override;
  void setApplication(const std::string& appId, wlr_buffer* icon, SkIRect tile) override;
  void setLabel(const std::string& appId, wlr_buffer* label) override;
  void setSplashColor(std::uint32_t argb) override;
  void setGestureColors(const BackPanel::Colors& colors) override { backPanel->setColors(colors); }
  void setRecentsArea(SkIRect area) override;
  void interfaceDrawn() override { enableOutput(); }
  void acknowledgeIcons(std::uint32_t serial) override { iconsAcknowledged = serial; }
  void setBackdrop(float strength) override;
  void dismissKeyboard() override;
  void setTakesBack(bool takes) override { takesBack = takes; }
  void setClipboard(foundation::UniqueFd files) override;
  void clearClipboard(std::uint32_t generation) override;
  // An item reached its tile on home, which now draws the icon itself.
  void arriveHome(std::uint64_t id);
  void submitPassword(std::string user, foundation::UniqueFd password) override;
  void completeSetup(std::string user, foundation::UniqueFd password) override;
  CompositorDelegate& delegate() override { return delegate_; }
  void interfaceEnded() override;

  foundation::MainLoop& loop;
  CompositorDelegate& delegate_;
  Options options;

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

  // From the bottom: background, bottom, applications, stage, top, blur, overlay,
  // keyboard, navigation, drag, lock. The navigation indicator lies over all but
  // what is dragged and the lock screen.
  wlr_scene_tree* backgroundTree = nullptr;
  wlr_scene_tree* bottomTree = nullptr;
  wlr_scene_tree* applications_ = nullptr;
  wlr_scene_tree* stageTree = nullptr;
  wlr_scene_tree* topTree = nullptr;
  wlr_scene_tree* backdropTree = nullptr;
  wlr_scene_tree* overlayTree = nullptr;
  wlr_scene_tree* navigationTree = nullptr;
  wlr_scene_tree* keyboardTree = nullptr;  // above the overlays, whose dialogs type on it
  wlr_scene_tree* dragTree = nullptr;      // what follows a finger that drags
  wlr_scene_tree* gestureTree = nullptr;   // the back gesture's indicator
  wlr_scene_tree* lockTree = nullptr;
  wlr_scene_rect* lockBackstop = nullptr;

  std::unique_ptr<LayerRenderer> layerRenderer;
  std::unique_ptr<Stage> stage;
  std::unique_ptr<SceneLayer> stageLayer;
  std::unique_ptr<BackdropBlur> backdrop;
  std::unique_ptr<SceneLayer> backdropLayer;
  std::unique_ptr<BackPanel> backPanel;
  std::unique_ptr<SceneLayer> backPanelLayer;
  // Launches that the user left before their windows came: those must not then
  // take the front.
  std::vector<Launch> dismissed;
  float backdropStrength = 0;  // as the overlay that is shown was drawn with
  float backdropAsked = 0;     // for the overlay's next buffer
  bool takesBack = false;      // the interface has something up that Back closes
  std::uint32_t iconSerial = 0;
  std::uint32_t iconsAcknowledged = 0;  // awaiting home's next buffer
  // Ends the wait for home to draw an icon, should it never commit.
  foundation::Source iconDeadline;
  foundation::Source sampleTimer;
  std::uint32_t samplePending = 0;  // a window to sample once the timer ends
  std::pair<std::uint32_t, std::uint32_t> barTones = {0, 0};  // as last sent
  std::unique_ptr<OutputState> output;
  std::vector<SceneLayer*> layers;
  std::string socket;
  float scale = 1;
  SkISize size = SkISize::MakeEmpty();  // of the output, in logical pixels
  bool displayOn = true;
  // The first modeset waits for the interface's first frame.
  bool enablePending = false;
  foundation::Source enableDeadline;
  bool stopping = false;
  foundation::Source animationTimer;

  std::unique_ptr<InterfaceChannel> channel;
  std::unique_ptr<InputMethodRelay> inputMethod;
  std::unique_ptr<ClipboardKeeper> clipboard;

  wlr_compositor* waylandCompositor = nullptr;
  wlr_xwayland* xwayland = nullptr;
  wlr_xdg_shell* xdgShell = nullptr;
  wlr_layer_shell_v1* layerShell = nullptr;
  wlr_session_lock_manager_v1* lockManager = nullptr;
  wlr_xdg_decoration_manager_v1* decorations = nullptr;
  wlr_xdg_activation_v1* activation = nullptr;
  wlr_idle_inhibit_manager_v1* idleInhibit = nullptr;
  std::map<wlr_idle_inhibitor_v1*, std::unique_ptr<Listener>> inhibitors;

  std::vector<std::unique_ptr<LayerSurface>> layerSurfaces;
  // The layer surface that the user touched last and that takes keys.
  LayerSurface* focusedLayer = nullptr;
  SkIRect usableArea = SkIRect::MakeEmpty();

  bool locked = false;
  // The next presented frame shows the lock alone.
  bool lockPending = false;
  std::uint32_t lockSequence = 0;  // of the output, as the lock took effect
  std::unique_ptr<SessionLock> sessionLock;
  foundation::Source unlockTimer;

  std::vector<std::unique_ptr<Toplevel>> toplevels;  // the most recently used last
  std::vector<std::unique_ptr<Popup>> popups;
  std::uint32_t lastWindow = 0;
  std::set<std::uint32_t> announced;  // windows the interface knows

  Front front = Front::Home;
  std::uint32_t active = 0;  // the window in front, or used last
  std::map<std::string, Application> applications;
  std::optional<Launch> launch;
  // The tokens that the compositor issued, and the launcher each was for.
  std::map<std::string, std::string> tokens;
  SkIRect recentsArea = SkIRect::MakeEmpty();
  float recentsScroll = 0;
  struct Switch {
    std::vector<std::uint32_t> order;  // the most recently used first
    int index = 0;
  };
  std::optional<Switch> quickSwitch;
  std::function<void()> closed;  // of closeApplications()
  foundation::Source closeDeadline;
  foundation::Source testTimer;  // of the test control

  wlr_seat* seat = nullptr;
  wlr_cursor* cursor = nullptr;
  wlr_xcursor_manager* cursorImages = nullptr;
  std::vector<std::unique_ptr<KeyboardDevice>> keyboards;
  // For keys that the compositor sends itself, such as Back.
  std::unique_ptr<KeyboardDevice> systemKeyboard;
  std::map<int, TouchPoint> touches;
  std::unique_ptr<DragSession> drag;

  NavigationGesture navigation;
  std::optional<int> navigationTouch;
  // Of the window as the gesture took it over, which may be in a transition.
  std::optional<Pose> gesturePose;
  foundation::Source holdTimer;
  std::vector<std::uint64_t> heldCards;  // shown around the window during a hold
  bool switching = false;                // the gesture has moved windows sideways
  BackGesture backGesture;
  std::optional<int> backTouch;
  // The button that acts as a finger while it is held.
  std::optional<std::uint32_t> pointerButton;
  // How the interface's home stands, which the compositor animates with the
  // windows and the interface draws: a swipe up from home shrinks it (hint),
  // recents comes over it (shown), and it goes back behind a window that opens
  // over it (behind).
  struct Overview {
    foundation::Animator hint{0, 0.002F};
    foundation::Animator shown{0, 0.002F};
    foundation::Animator behind{0, 0.002F};
    std::pair<float, float> sent = {0, 0};
    float sentBehind = 0;
  } overview;
  // The finger's travel as recents was engaged from home, while it is.
  std::optional<SkPoint> homeHold;

  struct RecentsTouch {
    int id = 0;
    SkPoint start = {0, 0};
    SkPoint last = {0, 0};
    float scrollStart = 0;
    std::uint32_t card = 0;
    enum class Axis { Undecided, Horizontal, Vertical } axis = Axis::Undecided;
    bool closingUp = false;  // the older cards have started to move over
    VelocityTracker velocity;
  };
  std::optional<RecentsTouch> recentsTouch;

  struct Listeners {
    Listener newOutput;
    Listener rendererLost;
    Listener newInput;
    Listener newToplevel;
    Listener newPopup;
    Listener newLayerSurface;
    Listener newLock;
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
    Listener selectionSet;
    Listener requestStartDrag;
    Listener startDrag;
    Listener keyboardFocus;
    Listener newX11Surface;
    Listener xwaylandReady;
  } listeners;
};

// A layer that a Content paints with Skia, as a buffer node of the scene graph.
class SceneLayer {
 public:
  SceneLayer(Compositor::Impl& server, wlr_scene_tree* tree, Content& content);
  ~SceneLayer();
  SceneLayer(const SceneLayer&) = delete;
  SceneLayer& operator=(const SceneLayer&) = delete;

  void setBounds(const SkIRect& bounds);
  SkIRect bounds() const { return bounds_; }
  void setVisible(bool visible);
  bool visible() const { return visible_; }
  void damage(const SkIRect& local);
  void requestFrame();
  // Forgets what was painted: the buffers go, and new ones are painted anew.
  void release();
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
