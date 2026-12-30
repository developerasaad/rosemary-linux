// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include <glib.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdarg>
#include <cstring>
#include <thread>
#include <utility>

#include "Graphics/Compositor/Devices.h"
#include "Graphics/Compositor/Server.h"
#include "Graphics/Compositor/Toplevel.h"
#include "include/core/SkCanvas.h"

namespace veyrune::graphics {

struct OutputState {
  wlr_output* output = nullptr;
  wlr_scene_output* sceneOutput = nullptr;
  Listener frame;
  Listener requestState;
  Listener destroy;
};

namespace {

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

}  // namespace

// Layers.

SceneLayer::SceneLayer(Compositor::Impl& owner, wlr_scene_tree* tree, Content& content)
    : server(owner),
      node(wlr_scene_buffer_create(tree, nullptr)),
      buffers(owner.layerRenderer->createBuffers()),
      content_(content) {
  wlr_scene_node_set_enabled(&node->node, false);
  node->node.data = this;
  node->point_accepts_input = [](wlr_scene_buffer* buffer, double* x, double* y) {
    auto* layer = static_cast<SceneLayer*>(buffer->node.data);
    return layer->content().accepts({static_cast<float>(*x), static_cast<float>(*y)});
  };
  server.layers.push_back(this);
}

SceneLayer::~SceneLayer() {
  server.cancelTouches(this);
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
    server.cancelTouches(this);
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

void SceneLayer::requestFrame() {
  frameRequested = true;
  server.scheduleFrame();
}

// The server.

Compositor::Impl::Impl(foundation::MainLoop& mainLoop, CompositorDelegate& owner)
    : loop(mainLoop), delegate(owner) {}

foundation::Result<void> Compositor::Impl::initialize(Options options) {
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

  waylandCompositor = wlr_compositor_create(display, 6, renderer);
  wlr_subcompositor_create(display);
  wlr_data_device_manager_create(display);
  wlr_viewporter_create(display);
  wlr_single_pixel_buffer_manager_v1_create(display);
  wlr_fractional_scale_manager_v1_create(display, 1);
  wlr_presentation_create(display, backend);
  // Screen capture only for tests: any client could read the screen with it.
  if (g_getenv("VEYRUNE_SCREENCOPY")) {
    wlr_screencopy_manager_v1_create(display);
  }

  outputLayout = wlr_output_layout_create(display);
  scene = wlr_scene_create();
  sceneLayout = wlr_scene_attach_output_layout(scene, outputLayout);
  // Clients learn the logical size of the output from this.
  wlr_xdg_output_manager_v1_create(display, outputLayout);
  bands[static_cast<std::size_t>(Band::Screen)] = wlr_scene_tree_create(&scene->tree);
  applications = wlr_scene_tree_create(&scene->tree);
  for (const Band band : {Band::Bars, Band::Overlay, Band::Keyboard}) {
    bands[static_cast<std::size_t>(band)] = wlr_scene_tree_create(&scene->tree);
  }
  wlr_scene_node_set_enabled(&applications->node, false);

  listeners.newOutput.connect(backend->events.new_output,
                              [this](void* data) { addOutput(static_cast<wlr_output*>(data)); });
  initializeWindows();
  initializeSeat();
  if (options.x11) {
    initializeX11();
  }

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
  return {};
}

void Compositor::Impl::addOutput(wlr_output* added) {
  if (!wlr_output_init_render(added, allocator, renderer)) {
    g_warning("compositor: cannot render to %s", added->name);
    return;
  }
  wlr_output_state state;
  wlr_output_state_init(&state);
  // A phone has one display; others stay off.
  const bool use = !output;
  wlr_output_state_set_enabled(&state, use);
  if (use) {
    if (wlr_output_mode* mode = wlr_output_preferred_mode(added)) {
      wlr_output_state_set_mode(&state, mode);
    } else {
      wlr_output_state_set_custom_mode(&state, 1080, 2400, 60000);
    }
    wlr_output_state_set_scale(&state, scale);
  }
  const bool committed = wlr_output_commit_state(added, &state);
  wlr_output_state_finish(&state);
  if (!use || !committed) {
    return;
  }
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
  output->destroy.connect(added->events.destroy, [this](void*) { output.reset(); });
  wlr_cursor_set_xcursor(cursor, cursorImages, "default");
  wlr_cursor_unset_image(cursor);
  delegate.outputChanged(logicalSize(), scale);
}

SkISize Compositor::Impl::logicalSize() const {
  if (!output) {
    return SkISize::MakeEmpty();
  }
  int width = 0;
  int height = 0;
  wlr_output_effective_resolution(output->output, &width, &height);
  return {width, height};
}

void Compositor::Impl::scheduleFrame() {
  if (output && displayOn) {
    wlr_output_schedule_frame(output->output);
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
    return;
  }
  const SkIRect changed = layer.dirty.getBounds();
  layer.dirty.setEmpty();
  pixman_region32_t region;
  const float x = static_cast<float>(pixels.width()) / static_cast<float>(bounds.width());
  const float y = static_cast<float>(pixels.height()) / static_cast<float>(bounds.height());
  const int left = static_cast<int>(std::floor(static_cast<float>(changed.left()) * x));
  const int top = static_cast<int>(std::floor(static_cast<float>(changed.top()) * y));
  const int right = static_cast<int>(std::ceil(static_cast<float>(changed.right()) * x));
  const int bottom = static_cast<int>(std::ceil(static_cast<float>(changed.bottom()) * y));
  pixman_region32_init_rect(&region, left, top, static_cast<unsigned>(std::max(right - left, 0)),
                            static_cast<unsigned>(std::max(bottom - top, 0)));
  wlr_scene_buffer_set_buffer_with_damage(layer.node, buffer, &region);
  pixman_region32_fini(&region);
  wlr_buffer_unlock(buffer);
}

void Compositor::Impl::renderFrame() {
  if (!output || !displayOn) {
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  // Over a copy, as content may show and hide layers while it advances.
  const std::vector<SceneLayer*> current = layers;
  for (SceneLayer* layer : current) {
    if (std::find(layers.begin(), layers.end(), layer) != layers.end() && layer->visible() &&
        std::exchange(layer->frameRequested, false)) {
      layer->content().frame(now);
    }
  }
  bool painted = false;
  bool animating = false;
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
  wlr_scene_output_commit(output->sceneOutput, nullptr);
  timespec time{};
  clock_gettime(CLOCK_MONOTONIC, &time);
  wlr_scene_output_send_frame_done(output->sceneOutput, &time);
  // An animation that changed nothing yet gets no page flip to continue from, and
  // asking for a frame at once would spin.
  if (animating && !painted) {
    animationTimer = loop.after(std::chrono::milliseconds(16), [this] { scheduleFrame(); });
  }
}

Compositor::Impl::~Impl() {
  if (source) {
    g_source_destroy(source);
    g_source_unref(source);
  }
  listeners.newX11Surface.disconnect();
  if (xwayland) {
    wlr_xwayland_destroy(xwayland);
  }
  if (display) {
    wl_display_destroy_clients(display);
  }
  popups.clear();
  toplevels.clear();
  inputs.clear();
  inhibitorEnds.clear();
  for (Listener* listener :
       {&listeners.newOutput,     &listeners.newInput,      &listeners.newToplevel,
        &listeners.newPopup,      &listeners.newDecoration, &listeners.activate,
        &listeners.newInhibitor,  &listeners.cursorMotion,  &listeners.cursorMotionAbsolute,
        &listeners.cursorButton,  &listeners.cursorAxis,    &listeners.cursorFrame,
        &listeners.touchDown,     &listeners.touchUp,       &listeners.touchMotion,
        &listeners.touchCancel,   &listeners.touchFrame,    &listeners.setSelection,
        &listeners.keyboardFocus, &listeners.newTextInput}) {
    listener->disconnect();
  }
  keyboards.clear();
  virtualKeyboard.reset();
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
  if (auto ready = impl->initialize(options); !ready) {
    return ready.error();
  }
  return std::unique_ptr<Compositor>(new Compositor(std::move(impl)));
}

foundation::Result<void> Compositor::start() { return impl_->start(); }

const std::string& Compositor::socket() const { return impl_->socket; }

std::string Compositor::x11Display() const {
  return impl_->xwayland && impl_->xwayland->display_name ? impl_->xwayland->display_name : "";
}

std::unique_ptr<Layer> Compositor::createLayer(Band band, Content& content) {
  return std::make_unique<SceneLayer>(*impl_, impl_->bands[static_cast<std::size_t>(band)],
                                      content);
}

void Compositor::setDisplayOn(bool on) {
  if (!impl_->output || impl_->displayOn == on) {
    impl_->displayOn = on;
    return;
  }
  impl_->displayOn = on;
  if (!on) {
    impl_->cancelTouches(nullptr);
  }
  wlr_output_state state;
  wlr_output_state_init(&state);
  wlr_output_state_set_enabled(&state, on);
  if (on) {
    wlr_output* output = impl_->output->output;
    if (wlr_output_mode* mode =
            output->current_mode ? output->current_mode : wlr_output_preferred_mode(output)) {
      wlr_output_state_set_mode(&state, mode);
    }
  }
  wlr_output_commit_state(impl_->output->output, &state);
  wlr_output_state_finish(&state);
  if (on) {
    for (SceneLayer* layer : impl_->layers) {
      layer->damage(SkIRect::MakeSize(layer->bounds().size()));
    }
    impl_->scheduleFrame();
  }
}

bool Compositor::displayOn() const { return impl_->displayOn; }

void Compositor::setLocked(bool locked) {
  if (locked == impl_->locked) {
    return;
  }
  impl_->locked = locked;
  impl_->cancelTouches(nullptr);
  impl_->updateWindowVisibility();
}

void Compositor::setWindowArea(const SkIRect& area) {
  if (area != impl_->windowArea) {
    impl_->windowArea = area;
    impl_->placeAll();
  }
}

void Compositor::setWindowsVisible(bool visible) {
  if (visible != impl_->windowsVisible) {
    impl_->windowsVisible = visible;
    impl_->updateWindowVisibility();
  }
}

void Compositor::setWindowTransition(float offset, float opacity) {
  impl_->windowOffset = offset;
  impl_->windowOpacity = opacity;
  wlr_scene_node_set_position(&impl_->applications->node, 0, static_cast<int>(offset));
  wlr_scene_node_for_each_buffer(
      &impl_->applications->node,
      [](wlr_scene_buffer* buffer, int, int, void* data) {
        wlr_scene_buffer_set_opacity(buffer, *static_cast<float*>(data));
      },
      &impl_->windowOpacity);
  impl_->scheduleFrame();
}

void Compositor::setClipboard(std::string text) {
  struct TextSource {
    wlr_data_source base{};
    std::string text;
  };
  static const wlr_data_source_impl kSource = {
      .send =
          [](wlr_data_source* source, const char*, std::int32_t fd) {
            std::string copy = reinterpret_cast<TextSource*>(source)->text;
            // On a thread of its own: a client that does not read must not stall
            // the compositor.
            std::thread([copy = std::move(copy), fd] {
              std::size_t done = 0;
              while (done < copy.size()) {
                const ssize_t written = write(fd, copy.data() + done, copy.size() - done);
                if (written <= 0) {
                  break;
                }
                done += static_cast<std::size_t>(written);
              }
              ::close(fd);
            }).detach();
          },
      .accept = nullptr,
      .destroy = [](wlr_data_source* source) { delete reinterpret_cast<TextSource*>(source); },
      .dnd_drop = nullptr,
      .dnd_finish = nullptr,
      .dnd_action = nullptr,
  };
  auto* source = new TextSource;
  source->text = std::move(text);
  wlr_data_source_init(&source->base, &kSource);
  for (const char* type : {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING"}) {
    auto** slot = static_cast<char**>(wl_array_add(&source->base.mime_types, sizeof(char*)));
    if (slot) {
      *slot = strdup(type);
    }
  }
  wlr_seat_set_selection(impl_->seat, &source->base, wl_display_next_serial(impl_->display));
}

bool Compositor::idleInhibited() const { return impl_->inhibitors > 0; }

bool Compositor::textInputWanted() const { return impl_->textWanted && !impl_->locked; }

void Compositor::type(const KeyEvent& event) { impl_->type(event); }

std::vector<Window> Compositor::windows() const {
  std::vector<Window> result;
  const Toplevel* active = impl_->activeToplevel();
  for (const auto& toplevel : impl_->toplevels) {
    if (toplevel->mapped && !toplevel->unmanaged()) {
      const char* title = toplevel->title();
      const char* appId = toplevel->appId();
      result.push_back(
          {toplevel->id, title ? title : "", appId ? appId : "", toplevel.get() == active});
    }
  }
  return result;
}

void Compositor::activate(std::uint64_t id) {
  if (Toplevel* toplevel = impl_->find(id)) {
    impl_->focusToplevel(toplevel);
  }
}

void Compositor::close(std::uint64_t id) {
  if (Toplevel* toplevel = impl_->find(id)) {
    if (toplevel->x11) {
      wlr_xwayland_surface_close(toplevel->x11);
    } else {
      wlr_xdg_toplevel_send_close(toplevel->handle);
    }
  }
}

void Compositor::injectTouch(const TouchEvent& event) {
  const auto time = static_cast<std::uint32_t>(event.time.count());
  const auto x = static_cast<double>(event.position.x());
  const auto y = static_cast<double>(event.position.y());
  switch (event.phase) {
    case TouchPhase::Down:
      if (impl_->delegate.userInput()) {
        impl_->touchDown(event.id, x, y, time);
      }
      break;
    case TouchPhase::Motion:
      impl_->touchMotion(event.id, x, y, time);
      break;
    case TouchPhase::Up:
      impl_->touchUp(event.id, time, false);
      break;
    case TouchPhase::Cancel:
      impl_->touchUp(event.id, time, true);
      break;
  }
}

}  // namespace veyrune::graphics
