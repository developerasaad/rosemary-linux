// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include <glib.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdarg>
#include <sstream>
#include <utility>

#include "Graphics/Compositor/BackdropBlur.h"
#include "Graphics/Compositor/Devices.h"
#include "Graphics/Compositor/OutputState.h"
#include "Graphics/Compositor/Server.h"
#include "Graphics/Compositor/Toplevel.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkPixmap.h"

namespace veyrune::graphics {

namespace {

// The display comes on by then even if the interface has drawn nothing.
constexpr std::chrono::seconds kFirstFrameWait{5};
constexpr std::chrono::seconds kCloseWaitAtExit{3};
constexpr int kLargestImage = 512;
constexpr std::size_t kMaxApplications = 1024;

// The Wayland event loop as a source of the GLib loop.
struct WaylandLoopSource {
  GSource base;
  Compositor::Impl* server;
};

gboolean prepareSource(GSource* source, gint* timeout) {
  Compositor::Impl& server = *reinterpret_cast<WaylandLoopSource*>(source)->server;
  // Idle work of wlroots, such as a scheduled frame, has no file descriptor.
  wl_event_loop_dispatch_idle(server.eventLoop);
  wl_display_flush_clients(server.display);
  *timeout = -1;
  return FALSE;
}

gboolean dispatchSource(GSource* source, GSourceFunc, gpointer) {
  Compositor::Impl& server = *reinterpret_cast<WaylandLoopSource*>(source)->server;
  wl_event_loop_dispatch(server.eventLoop, 0);
  return G_SOURCE_CONTINUE;
}

GSourceFuncs kWaylandLoop = {prepareSource, nullptr, dispatchSource, nullptr, nullptr, nullptr};

__attribute__((format(printf, 2, 0))) void logWlroots(wlr_log_importance importance,
                                                      const char* format, va_list arguments) {
  if (importance > WLR_ERROR) {
    return;
  }
  g_logv("wlroots", G_LOG_LEVEL_MESSAGE, format, arguments);
}

std::chrono::milliseconds now() {
  return std::chrono::milliseconds(static_cast<std::uint32_t>(g_get_monotonic_time() / 1000));
}

}  // namespace

// Layers that the compositor paints itself.

SceneLayer::SceneLayer(Compositor::Impl& owner, wlr_scene_tree* tree, Content& content)
    : server(owner),
      node(wlr_scene_buffer_create(tree, nullptr)),
      buffers(owner.layerRenderer->createBuffers()),
      content_(content) {
  wlr_scene_node_set_enabled(&node->node, false);
  // Never takes input.
  node->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
  server.layers.push_back(this);
}

SceneLayer::~SceneLayer() {
  std::erase(server.layers, this);
  wlr_scene_node_destroy(&node->node);
}

void SceneLayer::setBounds(const SkIRect& bounds) {
  if (bounds == bounds_) {
    return;
  }
  const bool resized = bounds.size() != bounds_.size();
  bounds_ = bounds;
  wlr_scene_node_set_position(&node->node, bounds.x(), bounds.y());
  if (resized && !bounds.isEmpty()) {
    wlr_scene_buffer_set_dest_size(node, bounds.width(), bounds.height());
    content_.resize(bounds.size());
    damage(SkIRect::MakeSize(bounds.size()));
  }
}

void SceneLayer::setVisible(bool visible) {
  if (visible == visible_) {
    return;
  }
  visible_ = visible;
  wlr_scene_node_set_enabled(&node->node, visible);
  if (visible) {
    damage(SkIRect::MakeSize(bounds_.size()));
  } else {
    server.scheduleFrame();
  }
}

void SceneLayer::damage(const SkIRect& local) {
  SkIRect clipped = local;
  if (clipped.intersect(SkIRect::MakeSize(bounds_.size()))) {
    dirty.op(clipped, SkRegion::kUnion_Op);
    if (visible_) {
      server.scheduleFrame();
    }
  }
}

void SceneLayer::release() {
  wlr_scene_buffer_set_buffer(node, nullptr);
  buffers = server.layerRenderer->createBuffers();
  dirty.setRect(SkIRect::MakeSize(bounds_.size()));
}

void SceneLayer::requestFrame() {
  frameRequested = true;
  server.scheduleFrame();
}

// The server.

Compositor::Impl::Impl(foundation::MainLoop& mainLoop, CompositorDelegate& owner)
    : loop(mainLoop), delegate_(owner) {}

foundation::Result<void> Compositor::Impl::initialize(Options given) {
  options = std::move(given);
  scale = options.scale;
  // A client that closes its end of a pipe must not end the compositor.
  std::signal(SIGPIPE, SIG_IGN);
  wlr_log_init(WLR_ERROR, logWlroots);

  display = wl_display_create();
  if (!display) {
    return foundation::Error{"compositor", "cannot create a Wayland display"};
  }
  eventLoop = wl_display_get_event_loop(display);
  backend = wlr_backend_autocreate(eventLoop, &session);
  if (!backend) {
    return foundation::Error{"compositor", "cannot create a backend"};
  }
  renderer = wlr_renderer_autocreate(backend);
  if (!renderer || !wlr_renderer_init_wl_display(renderer, display)) {
    return foundation::Error{"compositor", "cannot create a renderer"};
  }
  allocator = wlr_allocator_autocreate(backend, renderer);
  if (!allocator) {
    return foundation::Error{"compositor", "cannot create a buffer allocator"};
  }
  auto painting = createLayerRenderer(renderer, allocator);
  if (!painting) {
    return painting.error();
  }
  layerRenderer = std::move(painting).value();
  watchRenderer();

  // Before any client connects, so that the filter covers every global.
  channel = std::make_unique<InterfaceChannel>(loop, display, *this, options.interface,
                                               options.testHooks);

  waylandCompositor = wlr_compositor_create(display, 6, renderer);
  wlr_subcompositor_create(display);
  wlr_data_device_manager_create(display);
  wlr_viewporter_create(display);
  wlr_single_pixel_buffer_manager_v1_create(display);
  wlr_fractional_scale_manager_v1_create(display, 1);
  wlr_presentation_create(display, backend);
  // Screen capture only for tests: any client could read the screen with it.
  if (options.testHooks) {
    wlr_screencopy_manager_v1_create(display);
  }

  outputLayout = wlr_output_layout_create(display);
  scene = wlr_scene_create();
  sceneLayout = wlr_scene_attach_output_layout(scene, outputLayout);
  // Clients learn the logical size of the output from this.
  wlr_xdg_output_manager_v1_create(display, outputLayout);
  for (wlr_scene_tree** tree :
       {&backgroundTree, &bottomTree, &applications_, &stageTree, &topTree, &backdropTree,
        &overlayTree, &keyboardTree, &navigationTree, &dragTree, &gestureTree, &lockTree}) {
    *tree = wlr_scene_tree_create(&scene->tree);
  }
  constexpr float kBlack[4] = {0, 0, 0, 1};
  lockBackstop = wlr_scene_rect_create(lockTree, 0, 0, kBlack);
  wlr_scene_node_set_enabled(&lockBackstop->node, false);
  wlr_scene_node_set_enabled(&applications_->node, false);

  listeners.newOutput.connect(backend->events.new_output,
                              [this](void* data) { addOutput(static_cast<wlr_output*>(data)); });
  initializeLayers();
  initializeLock();
  initializeWindows();
  initializeSystemBars();
  initializeSeat();
  initializeDragAndDrop();
  clipboard = std::make_unique<ClipboardKeeper>(
      loop, display, seat, [this](std::uint32_t generation, const std::string& files) {
        channel->sendClipboard(generation, files);
      });
  inputMethod = std::make_unique<InputMethodRelay>(
      display, seat, [this](wlr_input_device* device) { addInput(device); });
  if (options.x11) {
    initializeX11();
  }

  stage = std::make_unique<Stage>(Stage::Source{
      .window = [this](SkCanvas& canvas, std::uint64_t id, const SkRect& rect,
                       float alpha) { drawWindow(canvas, id, rect, alpha); },
      .icon =
          [this](const std::string& appId) {
            const Application* known = application(appId);
            return known ? known->icon : sk_sp<SkImage>();
          },
      .label =
          [this](const std::string& appId) {
            const Application* known = application(appId);
            return known ? known->label : sk_sp<SkImage>();
          },
      .snapshot =
          [this](SkISize pixels, const std::function<void(SkCanvas&)>& draw) {
            return layerRenderer->snapshot(pixels, draw);
          },
      .hideIcon =
          [this](const std::string& icon, bool hidden) {
            channel->sendTileIcon(icon, hidden, ++iconSerial);
            return iconSerial;
          },
  });
  stage->setOutputScale(scale);
  stageLayer = std::make_unique<SceneLayer>(*this, stageTree, *stage);
  stage->attach(*stageLayer);
  backdrop = std::make_unique<BackdropBlur>(BackdropBlur::Source{
      .draw = [this](SkCanvas& canvas) { drawBelowOverlay(canvas); },
      .state = [this] { return belowOverlayState(); },
      .snapshot =
          [this](SkISize pixels, const std::function<void(SkCanvas&)>& draw) {
            return layerRenderer->snapshot(pixels, draw);
          },
  });
  backdrop->setOutputScale(scale);
  backdropLayer = std::make_unique<SceneLayer>(*this, backdropTree, *backdrop);
  backdrop->attach(*backdropLayer);
  backPanel = std::make_unique<BackPanel>();
  backPanelLayer = std::make_unique<SceneLayer>(*this, gestureTree, *backPanel);
  backPanel->attach(*backPanelLayer);

  const char* name = wl_display_add_socket_auto(display);
  if (!name) {
    return foundation::Error{"compositor", "cannot open a Wayland socket"};
  }
  socket = name;

  source = g_source_new(&kWaylandLoop, sizeof(WaylandLoopSource));
  reinterpret_cast<WaylandLoopSource*>(source)->server = this;
  g_source_add_unix_fd(source, wl_event_loop_get_fd(eventLoop),
                       static_cast<GIOCondition>(G_IO_IN | G_IO_ERR | G_IO_HUP));
  g_source_attach(source, loop.context());
  return {};
}

foundation::Result<void> Compositor::Impl::start() {
  if (!wlr_backend_start(backend)) {
    return foundation::Error{"compositor", "cannot start the backend"};
  }
  std::vector<std::string> environment = {"WAYLAND_DISPLAY=" + socket};
  if (xwayland && xwayland->display_name) {
    environment.push_back(std::string("DISPLAY=") + xwayland->display_name);
  }
  channel->start(std::move(environment));
  return {};
}

void Compositor::Impl::addOutput(wlr_output* added) {
  if (!wlr_output_init_render(added, allocator, renderer)) {
    g_warning("compositor: cannot render to %s", added->name);
    return;
  }
  // A phone has one display; others stay off.
  if (output) {
    wlr_output_state state;
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, false);
    wlr_output_commit_state(added, &state);
    wlr_output_state_finish(&state);
    return;
  }
  const wlr_output_mode* mode = wlr_output_preferred_mode(added);
  const int width = mode ? mode->width : 1080;
  const int height = mode ? mode->height : 2400;
  size = {static_cast<int>(std::lround(static_cast<float>(width) / scale)),
          static_cast<int>(std::lround(static_cast<float>(height) / scale))};
  output = std::make_unique<OutputState>();
  output->output = added;
  wlr_output_layout_output* placed = wlr_output_layout_add_auto(outputLayout, added);
  output->sceneOutput = wlr_scene_output_create(scene, added);
  wlr_scene_output_layout_add_output(sceneLayout, placed, output->sceneOutput);
  output->frame.connect(added->events.frame, [this](void*) { renderFrame(); });
  output->requestState.connect(added->events.request_state, [](void* data) {
    const auto* event = static_cast<wlr_output_event_request_state*>(data);
    wlr_output_commit_state(event->output, event->state);
  });
  output->present.connect(added->events.present, [this](void* data) {
    const auto* event = static_cast<const wlr_output_event_present*>(data);
    if (event->presented) {
      presented(event->commit_seq);
    }
  });
  output->destroy.connect(added->events.destroy, [this](void*) { output.reset(); });
  wlr_cursor_set_xcursor(cursor, cursorImages, "default");
  wlr_cursor_unset_image(cursor);
  wlr_scene_rect_set_size(lockBackstop, size.width(), size.height());
  stageLayer->setBounds(SkIRect::MakeSize(size));
  backdrop->setOutputScale(scale);
  backdropLayer->setBounds(SkIRect::MakeSize(size));
  arrangeLayers();
  // The frame on the display, such as the login screen's, stays until the
  // interface has drawn.
  enablePending = true;
  enableDeadline = loop.after(kFirstFrameWait, [this] {
    enableDeadline.reset();
    g_warning("compositor: the interface has not drawn yet");
    enableOutput();
  });
}

void Compositor::Impl::enableOutput() {
  if (!output || !displayOn) {
    return;
  }
  enablePending = false;
  enableDeadline.reset();
  wlr_output_state state;
  wlr_output_state_init(&state);
  wlr_output_state_set_enabled(&state, true);
  if (wlr_output_mode* mode = output->output->current_mode
                                  ? output->output->current_mode
                                  : wlr_output_preferred_mode(output->output)) {
    wlr_output_state_set_mode(&state, mode);
  } else {
    wlr_output_state_set_custom_mode(&state, 1080, 2400, 60000);
  }
  wlr_output_state_set_scale(&state, scale);
  for (SceneLayer* layer : layers) {
    if (layer->visible() && !layer->dirty.isEmpty()) {
      renderLayer(*layer);
    }
  }
  wlr_swapchain* swapchain = nullptr;
  if (wlr_output_configure_primary_swapchain(output->output, &state, &swapchain)) {
    wlr_scene_output_state_options built{};
    built.swapchain = swapchain;
    if (!wlr_scene_output_build_state(output->sceneOutput, &state, &built)) {
      g_warning("compositor: cannot draw the first frame");
    }
  }
  if (!wlr_output_commit_state(output->output, &state)) {
    g_warning("compositor: cannot turn %s on", output->output->name);
  }
  wlr_output_state_finish(&state);
  wlr_swapchain_destroy(swapchain);
  scheduleFrame();
}

void Compositor::Impl::preferScale(wlr_surface* surface) const {
  wlr_fractional_scale_v1_notify_scale(surface, static_cast<double>(scale));
  wlr_surface_set_preferred_buffer_scale(surface, static_cast<int>(std::ceil(scale)));
}

void Compositor::Impl::watchRenderer() {
  listeners.rendererLost.connect(renderer->events.lost, [this](void*) {
    // Outside the signal, which belongs to the renderer to be destroyed.
    loop.post([this] { recoverRenderer(); });
  });
}

void Compositor::Impl::recoverRenderer() {
  g_warning("compositor: the GPU was reset");
  wlr_renderer* fresh = wlr_renderer_autocreate(backend);
  wlr_allocator* pool = fresh ? wlr_allocator_autocreate(backend, fresh) : nullptr;
  std::unique_ptr<LayerRenderer> painting;
  if (pool) {
    if (auto made = createLayerRenderer(fresh, pool)) {
      painting = std::move(made).value();
    }
  }
  if (!painting) {
    if (pool) {
      wlr_allocator_destroy(pool);
    }
    if (fresh) {
      wlr_renderer_destroy(fresh);
    }
    delegate_.graphicsFailed();
    return;
  }
  listeners.rendererLost.disconnect();
  layerRenderer->abandon();
  for (SceneLayer* layer : layers) {
    layer->buffers.reset();
  }
  stage->forgetSnapshots();
  backdrop->forget();
  wlr_renderer* lost = std::exchange(renderer, fresh);
  wlr_allocator* unused = std::exchange(allocator, pool);
  layerRenderer = std::move(painting);
  wlr_compositor_set_renderer(waylandCompositor, renderer);
  if (output) {
    wlr_output_init_render(output->output, allocator, renderer);
  }
  wlr_allocator_destroy(unused);
  wlr_renderer_destroy(lost);
  for (SceneLayer* layer : layers) {
    layer->buffers = layerRenderer->createBuffers();
    layer->damage(SkIRect::MakeSize(layer->bounds().size()));
  }
  watchRenderer();
  // The clients' buffers went with the old renderer: they are asked to draw.
  channel->sendRedraw();
  for (const auto& window : toplevels) {
    if (window->mapped && window->handle) {
      wlr_xdg_surface_schedule_configure(window->handle->base);
    }
  }
  scheduleFrame();
}

void Compositor::Impl::scheduleFrame() {
  if (output && displayOn && !enablePending) {
    wlr_output_schedule_frame(output->output);
  }
}

void Compositor::Impl::presented(std::uint32_t commit) {
  if (lockPending && commit > lockSequence) {
    lockPending = false;
    delegate_.lockPresented();
  }
  if (locked && sessionLock && !sessionLock->announced && lockSurface()) {
    sessionLock->announced = true;
    wlr_session_lock_v1_send_locked(sessionLock->handle);
  }
}

void Compositor::Impl::renderLayer(SceneLayer& layer) {
  const SkIRect bounds = layer.bounds();
  const auto toPixels = [this](int value) {
    return static_cast<int>(std::lround(static_cast<float>(value) * scale));
  };
  // As the scene graph scales the node, so that pixels map one to one.
  const SkISize pixels = {toPixels(bounds.right()) - toPixels(bounds.x()),
                          toPixels(bounds.bottom()) - toPixels(bounds.y())};
  if (pixels.isEmpty()) {
    return;
  }
  wlr_buffer* buffer = layer.buffers->paint(pixels, [&](SkCanvas& canvas) {
    canvas.clear(SK_ColorTRANSPARENT);
    canvas.scale(static_cast<float>(pixels.width()) / static_cast<float>(bounds.width()),
                 static_cast<float>(pixels.height()) / static_cast<float>(bounds.height()));
    layer.content().paint(canvas);
  });
  if (!buffer) {
    g_warning("compositor: no buffer to draw into");
    return;
  }
  layer.dirty.setEmpty();
  wlr_scene_buffer_set_buffer_with_damage(layer.node, buffer, nullptr);
  wlr_buffer_unlock(buffer);
}

void Compositor::Impl::renderFrame() {
  if (!output || !displayOn || enablePending) {
    return;
  }
  const auto time = std::chrono::steady_clock::now();
  // Over a copy, as content may show and hide layers while it advances.
  const std::vector<SceneLayer*> current = layers;
  for (SceneLayer* layer : current) {
    if (std::find(layers.begin(), layers.end(), layer) != layers.end() && layer->visible() &&
        std::exchange(layer->frameRequested, false)) {
      layer->content().frame(time);
    }
  }
  const bool overviewing = advanceOverview(time);
  // After the transitions advanced, as the blur shows them.
  backdrop->update(backdropStrength, overlayShown());
  bool painted = false;
  bool animating = overviewing;
  for (SceneLayer* layer : layers) {
    if (!layer->visible()) {
      continue;
    }
    if (!layer->dirty.isEmpty()) {
      renderLayer(*layer);
      painted = true;
    }
    animating = animating || layer->frameRequested;
  }
  if (!wlr_scene_output_commit(output->sceneOutput, nullptr)) {
    g_warning("compositor: cannot show a frame");
  }
  refocusDrag();
  timespec done{};
  clock_gettime(CLOCK_MONOTONIC, &done);
  wlr_scene_output_send_frame_done(output->sceneOutput, &done);
  // Windows that are not yet shown, and the one in a transition, keep drawing.
  for (const auto& window : toplevels) {
    if (window->mapped && (!window->revealed || (window->id == active && stage->has(window->id)))) {
      wlr_surface_for_each_surface(
          window->surface(),
          [](wlr_surface* surface, int, int, void* data) {
            wlr_surface_send_frame_done(surface, static_cast<const timespec*>(data));
          },
          &done);
    }
  }
  // An animation that changed nothing yet gets no page flip to continue from, and
  // asking for a frame at once would spin.
  if (animating && !painted) {
    animationTimer = loop.after(std::chrono::milliseconds(16), [this] { scheduleFrame(); });
  }
}

sk_sp<SkImage> Compositor::Impl::readImage(wlr_buffer* buffer) {
  void* data = nullptr;
  std::uint32_t format = 0;
  std::size_t stride = 0;
  if (buffer->width > kLargestImage || buffer->height > kLargestImage ||
      !wlr_buffer_begin_data_ptr_access(buffer, WLR_BUFFER_DATA_PTR_ACCESS_READ, &data, &format,
                                        &stride)) {
    return nullptr;
  }
  sk_sp<SkImage> image;
  if (format == DRM_FORMAT_ARGB8888) {
    const SkPixmap pixels(SkImageInfo::Make(buffer->width, buffer->height, kBGRA_8888_SkColorType,
                                            kPremul_SkAlphaType),
                          data, stride);
    image = SkImages::RasterFromPixmapCopy(pixels);
  }
  wlr_buffer_end_data_ptr_access(buffer);
  return image;
}

void Compositor::Impl::interfaceBound() {
  channel->sendMode(options.mode, options.user);
  channel->sendLocked(locked);
  channel->sendDisplay(displayOn);
  channel->sendFront(static_cast<std::uint32_t>(front));
  announced.clear();
  windowsChanged();
  backdropAsked = 0;
  backdropStrength = 0;
  takesBack = false;
  iconsAcknowledged = 0;
  channel->sendReady();
  // After ready, as the interface has its home screen only then.
  stage->announceIcons();
  clipboard->announce();
  overview.sent = {0, 0};
  overview.sentBehind = 0;
  sendOverview();
  barTones = {0, 0};
  updateBarTones();
}

Application* Compositor::Impl::applicationFor(const std::string& appId) {
  if (appId.empty() || (applications.size() >= kMaxApplications && !applications.contains(appId))) {
    return nullptr;
  }
  return &applications[appId];
}

void Compositor::Impl::setApplication(const std::string& appId, wlr_buffer* icon, SkIRect tile) {
  Application* known = applicationFor(appId);
  if (!known) {
    return;
  }
  if (icon) {
    known->icon = readImage(icon);
  }
  if (const SkIRect before = known->tile; before != tile) {
    known->tile = tile;
    // What is on its way to the tile follows it.
    if (tile.isEmpty()) {
      for (const std::uint64_t id : stage->ids()) {
        if (stage->linkedIcon(id) == appId) {
          stage->unlinkIcon(id);
        }
      }
    } else {
      stage->redirect(appId, SkRect::Make(before), SkRect::Make(tile),
                      foundation::Curve::spring(0.3F, 1.0F));
    }
  }
  if (!stage->empty()) {
    stage->repaint();
  }
}

void Compositor::Impl::setLabel(const std::string& appId, wlr_buffer* label) {
  if (Application* known = applicationFor(appId)) {
    known->label = readImage(label);
    if (!stage->empty()) {
      stage->repaint();
    }
  }
}

void Compositor::Impl::setSplashColor(std::uint32_t argb) { stage->setSplashColor(argb); }

void Compositor::Impl::setBackdrop(float strength) { backdropAsked = strength; }

void Compositor::Impl::setClipboard(foundation::UniqueFd files) {
  std::string text;
  char buffer[65536];
  while (text.size() <= foundation::kMaximumSelectionBytes) {
    const ssize_t count = read(files.get(), buffer, sizeof(buffer));
    if (count <= 0) {
      break;
    }
    text.append(buffer, static_cast<std::size_t>(count));
  }
  if (const auto selection = foundation::parseCopiedFiles(text); selection && clipboard) {
    clipboard->offer(*selection);
  }
}

void Compositor::Impl::clearClipboard(std::uint32_t generation) {
  if (clipboard) {
    clipboard->clear(generation);
  }
}

void Compositor::Impl::dismissKeyboard() {
  if (inputMethod) {
    inputMethod->dismiss();
  }
}

bool Compositor::Impl::overlayShown() const {
  if (locked) {
    return false;
  }
  return std::any_of(layerSurfaces.begin(), layerSurfaces.end(), [this](const auto& each) {
    const wlr_layer_surface_v1* handle = each->handle;
    return handle->surface->mapped && each->scene->tree->node.parent == overlayTree;
  });
}

void Compositor::Impl::setRecentsArea(SkIRect area) {
  recentsArea = area;
  if (front == Front::Recents) {
    layoutRecents(foundation::Curve::spring(0.3F, 1.0F));
  }
}

void Compositor::Impl::submitPassword(std::string user, foundation::UniqueFd password) {
  delegate_.passwordSubmitted(std::move(user), std::move(password));
}

void Compositor::Impl::completeSetup(std::string user, foundation::UniqueFd password) {
  delegate_.setupCompleted(std::move(user), std::move(password));
}

void Compositor::Impl::interfaceEnded() { delegate_.interfaceFailed(); }

Compositor::Impl::~Impl() {
  stopping = true;
  if (source) {
    g_source_destroy(source);
    g_source_unref(source);
  }
  // Before clients go and leave their selections behind.
  listeners.selectionSet.disconnect();
  clipboard.reset();
  listeners.newX11Surface.disconnect();
  if (xwayland) {
    wlr_xwayland_destroy(xwayland);
  }
  // With the channel and the stage still there: unmapping windows tell both.
  if (display) {
    wl_display_destroy_clients(display);
  }
  channel.reset();
  popups.clear();
  toplevels.clear();
  inhibitors.clear();
  layerSurfaces.clear();
  sessionLock.reset();
  inputMethod.reset();
  for (Listener* listener :
       {&listeners.newOutput,        &listeners.rendererLost,  &listeners.newInput,
        &listeners.newToplevel,      &listeners.newPopup,      &listeners.newLayerSurface,
        &listeners.newLock,          &listeners.newDecoration, &listeners.activate,
        &listeners.newInhibitor,     &listeners.cursorMotion,  &listeners.cursorMotionAbsolute,
        &listeners.cursorButton,     &listeners.cursorAxis,    &listeners.cursorFrame,
        &listeners.touchDown,        &listeners.touchUp,       &listeners.touchMotion,
        &listeners.touchCancel,      &listeners.touchFrame,    &listeners.setSelection,
        &listeners.requestStartDrag, &listeners.startDrag}) {
    listener->disconnect();
  }
  drag.reset();
  keyboards.clear();
  systemKeyboard.reset();
  // The stage's layer before the stage, and both before the renderer.
  stageLayer.reset();
  stage.reset();
  backdropLayer.reset();
  backdrop.reset();
  backPanelLayer.reset();
  backPanel.reset();
  applications.clear();
  output.reset();
  layerRenderer.reset();
  if (scene) {
    wlr_scene_node_destroy(&scene->tree.node);
  }
  if (cursor) {
    wlr_cursor_destroy(cursor);
  }
  if (cursorImages) {
    wlr_xcursor_manager_destroy(cursorImages);
  }
  if (allocator) {
    wlr_allocator_destroy(allocator);
  }
  if (renderer) {
    wlr_renderer_destroy(renderer);
  }
  if (backend) {
    wlr_backend_destroy(backend);
  }
  if (display) {
    wl_display_destroy(display);
  }
}

// The public interface.

Compositor::Compositor(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

Compositor::~Compositor() = default;

foundation::Result<std::unique_ptr<Compositor>> Compositor::create(foundation::MainLoop& loop,
                                                                   CompositorDelegate& delegate,
                                                                   Options options) {
  auto impl = std::make_unique<Impl>(loop, delegate);
  if (auto ready = impl->initialize(std::move(options)); !ready) {
    return ready.error();
  }
  return std::unique_ptr<Compositor>(new Compositor(std::move(impl)));
}

foundation::Result<void> Compositor::start() { return impl_->start(); }

const std::string& Compositor::socket() const { return impl_->socket; }

std::string Compositor::x11Display() const {
  return impl_->xwayland && impl_->xwayland->display_name ? impl_->xwayland->display_name : "";
}

void Compositor::setDisplayOn(bool on) {
  if (impl_->displayOn == on) {
    return;
  }
  impl_->displayOn = on;
  impl_->channel->sendDisplay(on);
  if (!impl_->output) {
    return;
  }
  if (on) {
    for (SceneLayer* layer : impl_->layers) {
      layer->damage(SkIRect::MakeSize(layer->bounds().size()));
    }
    impl_->enableOutput();
    return;
  }
  impl_->cancelTouches();
  wlr_output_state state;
  wlr_output_state_init(&state);
  wlr_output_state_set_enabled(&state, false);
  if (!wlr_output_commit_state(impl_->output->output, &state)) {
    g_warning("compositor: cannot turn the display off");
  }
  wlr_output_state_finish(&state);
  if (impl_->lockPending) {
    impl_->lockPending = false;
    impl_->delegate_.lockPresented();
  }
}

bool Compositor::displayOn() const { return impl_->displayOn; }

void Compositor::setLocked(bool locked) { impl_->setLocked(locked); }

void Compositor::setAuthentication(bool busy, const std::string& message) {
  impl_->channel->sendAuthentication(busy, message);
}

void Compositor::showMessage(const std::string& message) { impl_->channel->sendMessage(message); }

void Compositor::showPowerMenu() { impl_->channel->sendPowerMenu(); }

void Compositor::volumeKey(int direction) { impl_->channel->sendVolumeKey(direction); }

void Compositor::setMode(SessionMode mode, std::string user) {
  impl_->options.mode = mode;
  impl_->options.user = std::move(user);
  impl_->channel->sendMode(mode, impl_->options.user);
}

bool Compositor::idleInhibited() const {
  if (impl_->locked || impl_->front != Front::Application) {
    return false;
  }
  // Only windows that are in front may keep the display awake.
  const Toplevel* current = impl_->find(impl_->active);
  return current &&
         std::any_of(
             impl_->inhibitors.begin(), impl_->inhibitors.end(), [current](const auto& each) {
               return each.first->surface &&
                      wlr_surface_get_root_surface(each.first->surface) == current->surface();
             });
}

void Compositor::closeApplications(std::function<void()> done) {
  Impl& server = *impl_;
  server.closed = std::move(done);
  for (const auto& window : server.toplevels) {
    if (window->mapped && !window->unmanaged()) {
      if (window->x11) {
        wlr_xwayland_surface_close(window->x11);
      } else {
        wlr_xdg_toplevel_send_close(window->handle);
      }
    }
  }
  server.closeDeadline = server.loop.after(kCloseWaitAtExit, [&server] {
    if (const auto callback = std::exchange(server.closed, nullptr)) {
      callback();
    }
  });
  server.windowsChanged();
}

void Compositor::control(const std::string& line) {
  Impl& server = *impl_;
  if (!server.options.testHooks) {
    return;
  }
  std::istringstream words(line);
  std::string command;
  words >> command;
  constexpr int kFinger = 9;
  if (command == "lift") {
    server.touchUp(kFinger, static_cast<std::uint32_t>(now().count()), false);
  } else if (command == "tap" || command == "swipe" || command == "hold" || command == "drag") {
    // As a finger's: it counts against the idle time, and a dark display takes none.
    if (!server.delegate_.userInput()) {
      return;
    }
    double x = 0;
    double y = 0;
    double endX = 0;
    double endY = 0;
    words >> x >> y;
    if (command == "tap") {
      endX = x;
      endY = y;
    } else {
      words >> endX >> endY;
    }
    constexpr int kSteps = 8;
    const auto time = static_cast<std::uint32_t>(now().count());
    const std::uint32_t start = time - 16 * kSteps;
    server.touchDown(kFinger, x, y, start);
    for (int step = 1; command != "tap" && step <= kSteps; ++step) {
      const double part = static_cast<double>(step) / kSteps;
      server.touchMotion(kFinger, x + (endX - x) * part, y + (endY - y) * part,
                         start + static_cast<std::uint32_t>(16 * step));
    }
    if (command == "drag") {
      // The finger stays down until "lift".
      server.scheduleHold();
      return;
    }
    if (command == "hold") {
      // The finger rests, then lifts.
      server.scheduleHold();
      server.testTimer = server.loop.after(std::chrono::milliseconds(600), [&server] {
        server.touchUp(kFinger, static_cast<std::uint32_t>(now().count()), false);
      });
      return;
    }
    server.touchUp(kFinger, time, false);
  } else if (command == "carry") {
    // Held until it counts as held, then moved, as to drag what is there; the
    // finger stays down until "lift".
    if (!server.delegate_.userInput()) {
      return;
    }
    double x = 0;
    double y = 0;
    double endX = 0;
    double endY = 0;
    words >> x >> y >> endX >> endY;
    server.touchDown(kFinger, x, y, static_cast<std::uint32_t>(now().count()));
    server.testTimer =
        server.loop.after(std::chrono::milliseconds(600), [&server, x, y, endX, endY] {
          server.testTimer.reset();
          constexpr int kSteps = 8;
          for (int step = 1; step <= kSteps; ++step) {
            const double part = static_cast<double>(step) / kSteps;
            server.touchMotion(kFinger, x + (endX - x) * part, y + (endY - y) * part,
                               static_cast<std::uint32_t>(now().count()));
          }
          // Once the client has started its drag, the finger moves once more.
          server.testTimer =
              server.loop.after(std::chrono::milliseconds(300), [&server, endX, endY] {
                server.touchMotion(kFinger, endX, endY, static_cast<std::uint32_t>(now().count()));
              });
        });
  } else if (command == "home") {
    server.goHome(true);
  } else if (command == "recents") {
    server.showRecents();
  } else if (command == "back") {
    server.back();
  } else if (command == "state") {
    g_message("lock state: %s", server.locked ? "locked" : "unlocked");
    g_message("front: %u windows: %zu keyboard: %d", static_cast<unsigned>(server.front),
              server.recentWindows().size(),
              server.inputMethod && server.inputMethod->shown() ? 1 : 0);
  } else {
    server.channel->sendControl(line);
  }
}

}  // namespace veyrune::graphics
