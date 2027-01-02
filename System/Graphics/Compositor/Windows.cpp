// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The window registry: every application window, its identity, state and
// geometry, from which home, recents and activation all read. Windows fill the
// area between the bars, dialogs are centred in it, and a new window is shown
// once its first frame has its size. No decorations are drawn: a window is closed
// from recents, or by its application.
#include <glib.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "Foundation/Text.h"
#include "Graphics/Compositor/OutputState.h"
#include "Graphics/Compositor/Server.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkSamplingOptions.h"

namespace veyrune::graphics {

namespace {

// A client that has not drawn at its size by then is shown as it is.
constexpr std::chrono::milliseconds kRevealWait{250};
constexpr std::size_t kTitleBytes = 256;

struct Draw {
  SkCanvas* canvas;
  LayerRenderer* renderer;
  float alpha;
};

void drawSurface(wlr_surface* surface, int x, int y, void* data) {
  const auto* draw = static_cast<const Draw*>(data);
  wlr_texture* texture = wlr_surface_get_texture(surface);
  if (!texture) {
    return;
  }
  const sk_sp<SkImage> image = draw->renderer->image(texture);
  if (!image) {
    return;
  }
  wlr_fbox source{};
  wlr_surface_get_buffer_source_box(surface, &source);
  SkPaint paint;
  paint.setAlphaf(draw->alpha);
  draw->canvas->drawImageRect(
      image,
      SkRect::MakeXYWH(static_cast<float>(source.x), static_cast<float>(source.y),
                       static_cast<float>(source.width), static_cast<float>(source.height)),
      SkRect::MakeXYWH(static_cast<float>(x), static_cast<float>(y),
                       static_cast<float>(surface->current.width),
                       static_cast<float>(surface->current.height)),
      SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), &paint,
      SkCanvas::kStrict_SrcRectConstraint);
}

}  // namespace

void Compositor::Impl::initializeWindows() {
  xdgShell = wlr_xdg_shell_create(display, 5);
  listeners.newToplevel.connect(xdgShell->events.new_toplevel, [this](void* data) {
    addToplevel(static_cast<wlr_xdg_toplevel*>(data));
  });
  listeners.newPopup.connect(xdgShell->events.new_popup, [this](void* data) {
    auto* popup = static_cast<wlr_xdg_popup*>(data);
    wlr_xdg_surface* parent =
        popup->parent ? wlr_xdg_surface_try_from_wlr_surface(popup->parent) : nullptr;
    // Popups of layer surfaces are added by their surface.
    if (parent && parent->data) {
      addPopup(popup, static_cast<wlr_scene_tree*>(parent->data));
    }
  });

  wlr_server_decoration_manager_set_default_mode(wlr_server_decoration_manager_create(display),
                                                 WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);
  decorations = wlr_xdg_decoration_manager_v1_create(display);
  listeners.newDecoration.connect(decorations->events.new_toplevel_decoration, [this](void* data) {
    auto* decoration = static_cast<wlr_xdg_toplevel_decoration_v1*>(data);
    for (const auto& window : toplevels) {
      if (window->x11 || window->handle != decoration->toplevel) {
        continue;
      }
      Toplevel* owner = window.get();
      owner->decoration = decoration;
      // Server side, with none drawn: clients add no title bars of their own.
      const auto apply = [owner](void*) {
        if (owner->decoration && owner->handle->base->initialized) {
          wlr_xdg_toplevel_decoration_v1_set_mode(owner->decoration,
                                                  WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
        }
      };
      owner->decorationMode.connect(decoration->events.request_mode, apply);
      owner->decorationDestroy.connect(decoration->events.destroy, [owner](void*) {
        owner->decoration = nullptr;
        owner->decorationMode.disconnect();
        owner->decorationDestroy.disconnect();
      });
      apply(nullptr);
    }
  });

  activation = wlr_xdg_activation_v1_create(display);
  listeners.activate.connect(activation->events.request_activate, [this](void* data) {
    const auto* event = static_cast<wlr_xdg_activation_v1_request_activate_event*>(data);
    const char* name = wlr_xdg_activation_token_v1_get_name(event->token);
    const auto issued = name ? tokens.find(name) : tokens.end();
    // A token that the compositor issued, or one from the user's own input; any
    // other would let a window take the screen by itself.
    if (locked || (issued == tokens.end() && !event->token->seat)) {
      return;
    }
    const std::string launcher = issued != tokens.end() ? issued->second : std::string();
    if (launch && name && launch->token == name) {
      launch->surface = event->surface;
    }
    for (const auto& window : toplevels) {
      if (window->mapped && window->revealed && window->surface() == event->surface) {
        // A launch that only raised a running window ends with it.
        if (launch && name && launch->token == name) {
          finishLaunch(*window);
        } else {
          activate(*window, true, launcher);
        }
        // A token brings a window up once.
        if (issued != tokens.end()) {
          tokens.erase(issued);
        }
        return;
      }
    }
  });

  idleInhibit = wlr_idle_inhibit_v1_create(display);
  listeners.newInhibitor.connect(idleInhibit->events.new_inhibitor, [this](void* data) {
    auto* inhibitor = static_cast<wlr_idle_inhibitor_v1*>(data);
    auto end = std::make_unique<Listener>();
    end->connect(inhibitor->events.destroy,
                 [this, inhibitor](void*) { inhibitors.erase(inhibitor); });
    inhibitors.emplace(inhibitor, std::move(end));
  });
}

Toplevel* Compositor::Impl::find(std::uint32_t id) const {
  for (const auto& window : toplevels) {
    if (window->id == id) {
      return window.get();
    }
  }
  return nullptr;
}

std::vector<Toplevel*> Compositor::Impl::recentWindows() const {
  std::vector<Toplevel*> result;
  for (auto it = toplevels.rbegin(); it != toplevels.rend(); ++it) {
    Toplevel* window = it->get();
    if (window->mapped && window->revealed && !window->unmanaged() && !window->isChild()) {
      result.push_back(window);
    }
  }
  return result;
}

namespace {

// By its name, or else by one that differs from it in case only.
template <typename Map>
auto findByName(Map& applications, const std::string& appId) {
  auto found = applications.find(appId);
  if (found != applications.end()) {
    return found;
  }
  for (found = applications.begin(); found != applications.end(); ++found) {
    if (g_ascii_strcasecmp(found->first.c_str(), appId.c_str()) == 0) {
      break;
    }
  }
  return found;
}

}  // namespace

const Application* Compositor::Impl::application(const std::string& appId) const {
  const auto found = findByName(applications, appId);
  return found == applications.end() ? nullptr : &found->second;
}

std::string Compositor::Impl::iconOf(const std::string& appId) const {
  const auto found = findByName(applications, appId);
  return found == applications.end() || found->second.tile.isEmpty() ? std::string() : found->first;
}

void Compositor::Impl::windowsChanged() {
  updateVisibility();
  updateFocus();
  std::set<std::uint32_t> current;
  for (auto it = toplevels.begin(); it != toplevels.end(); ++it) {
    const Toplevel& window = **it;
    if (!window.mapped || !window.revealed || window.unmanaged()) {
      continue;
    }
    current.insert(window.id);
    std::uint32_t state = 0;
    if (front == Front::Application && window.id == active) {
      state |= 1;  // active
    }
    if (window.minimized) {
      state |= 2;  // minimized
    }
    channel->sendWindow(window.id, services::displayText(window.appId(), kTitleBytes),
                        services::displayText(window.title(), kTitleBytes), state);
  }
  for (const std::uint32_t id : announced) {
    if (!current.contains(id)) {
      channel->sendWindowClosed(id);
    }
  }
  announced = std::move(current);
  if (closed && announced.empty()) {
    const auto done = std::exchange(closed, nullptr);
    closeDeadline.reset();
    done();
  }
}

void Compositor::Impl::configureNew(Toplevel& window) {
  wlr_xdg_surface* base = window.handle->base;
  if (window.decoration) {
    wlr_xdg_toplevel_decoration_v1_set_mode(window.decoration,
                                            WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
  }
  // No minimize, maximize or window menu controls for the client to draw.
  wlr_xdg_toplevel_set_wm_capabilities(window.handle, WLR_XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN);
  preferScale(base->surface);
  if (const SkIRect area = areaOf(window); !area.isEmpty()) {
    wlr_xdg_toplevel_set_bounds(window.handle, area.width(), area.height());
  }
  // The answer to the first commit must be a configure.
  wlr_xdg_surface_schedule_configure(base);
  place(window);
}

void Compositor::Impl::place(Toplevel& window) {
  if (usableArea.isEmpty()) {
    return;
  }
  const SkIRect area = usableArea;
  if (window.x11) {
    wlr_xwayland_surface* x = window.x11;
    if (window.unmanaged()) {
      if (window.tree) {
        wlr_scene_node_set_position(&window.tree->node, x->x, x->y);
      }
      return;
    }
    // A dialog keeps its size where it fits and is centred; others fill the area.
    int width = area.width();
    int height = area.height();
    if (x->parent && x->width > 0 && x->height > 0) {
      width = std::min<int>(x->width, width);
      height = std::min<int>(x->height, height);
    }
    const int left = area.x() + (area.width() - width) / 2;
    const int top = area.y() + (area.height() - height) / 2;
    wlr_xwayland_surface_configure(
        x, static_cast<std::int16_t>(left), static_cast<std::int16_t>(top),
        static_cast<std::uint16_t>(width), static_cast<std::uint16_t>(height));
    if (window.tree) {
      wlr_scene_node_set_position(&window.tree->node, left, top);
    }
    updateStrips(window);
    return;
  }
  if (!window.handle->base->initialized) {
    return;
  }
  wlr_box geometry{};
  wlr_xdg_surface_get_geometry(window.handle->base, &geometry);
  // Before the configure that they apply with.
  sendSafeArea(window);
  if (!window.handle->parent) {
    const SkIRect whole = areaOf(window);
    wlr_xdg_toplevel_set_maximized(window.handle, true);
    wlr_xdg_toplevel_set_size(window.handle, whole.width(), whole.height());
    wlr_scene_node_set_position(&window.tree->node, whole.x(), whole.y());
    updateStrips(window);
    return;
  }
  // A dialog keeps its own size, unless it does not fit.
  if (geometry.width > area.width() || geometry.height > area.height()) {
    wlr_xdg_toplevel_set_size(window.handle, std::min(geometry.width, area.width()),
                              std::min(geometry.height, area.height()));
  }
  wlr_scene_node_set_position(&window.tree->node,
                              area.x() + std::max(0, (area.width() - geometry.width) / 2),
                              area.y() + std::max(0, (area.height() - geometry.height) / 2));
  // A window that became a dialog loses the strips it had.
  updateStrips(window);
}

void Compositor::Impl::placeAll() {
  for (const auto& window : toplevels) {
    if (window->mapped || window->handle) {
      place(*window);
    }
  }
  if (front == Front::Recents) {
    layoutRecents(foundation::Curve::spring(0.3F, 1.0F));
  }
}

void Compositor::Impl::checkReveal(Toplevel& window) {
  if (window.revealed || !window.mapped) {
    return;
  }
  // Dialogs and X11 windows keep their sizes; the others must fill the area.
  if (const SkIRect area = areaOf(window); !window.isChild() && !window.x11 && !area.isEmpty()) {
    wlr_box geometry{};
    wlr_xdg_surface_get_geometry(window.handle->base, &geometry);
    if (geometry.width != area.width() || geometry.height != area.height()) {
      if (!window.revealTimer) {
        Toplevel* waiting = &window;
        window.revealTimer = loop.after(kRevealWait, [this, waiting] {
          waiting->revealTimer.reset();
          reveal(*waiting);
        });
      }
      // The client may wait for a frame callback before it draws again.
      scheduleFrame();
      return;
    }
  }
  reveal(window);
}

void Compositor::Impl::reveal(Toplevel& window) {
  if (window.revealed || !window.mapped) {
    return;
  }
  window.revealTimer.reset();
  window.revealed = true;
  // Its strips and the bars' tones are right from its first frame.
  sampleEdges(window);
  if (locked) {
    windowsChanged();
    return;
  }
  // The window of a launch that the user left waits in recents. Before the
  // current launch, which takes any new client's window for its own.
  const auto now = std::chrono::steady_clock::now();
  std::erase_if(dismissed, [now](const Launch& left) { return left.until < now; });
  const auto left = std::find_if(dismissed.begin(), dismissed.end(),
                                 [&window](const Launch& each) { return named(each, window); });
  if (left != dismissed.end() && !(launch && named(*launch, window))) {
    dismissed.erase(left);
    windowsChanged();
    return;
  }
  if (belongsToLaunch(window)) {
    finishLaunch(window);
    return;
  }
  if (window.isChild()) {
    const Toplevel* current = find(active);
    // A dialog of the window in front comes to the front with it.
    if (front == Front::Application && current && window.childOf(*current)) {
      activate(window, false);
      return;
    }
    windowsChanged();
    return;
  }
  // A new window comes to the front, unless the user is elsewhere and it belongs
  // to an application that was already running.
  const bool alreadyRunning =
      std::any_of(toplevels.begin(), toplevels.end(), [&window](const auto& other) {
        return other.get() != &window && other->mapped && other->client() == window.client();
      });
  if (launch || (front != Front::Application && alreadyRunning)) {
    windowsChanged();
    return;
  }
  activate(window, true);
}

void Compositor::Impl::onMap(Toplevel& window) {
  window.mapped = true;
  place(window);
  if (window.unmanaged()) {
    window.revealed = true;
    updateVisibility();
    return;
  }
  checkReveal(window);
}

void Compositor::Impl::onUnmap(Toplevel& window) {
  const bool wasShown = front == Front::Application && window.id == active;
  const bool wasRevealed = window.revealed;
  if (stopping) {
    stage->remove(window.id);
  } else if (wasShown && wasRevealed && !stage->has(window.id) && !window.unmanaged()) {
    closeAnimated(window);
  } else if (stage->has(window.id)) {
    // Keep drawing it while it leaves.
    stage->freeze(window.id, logicalSize());
    // What is on its way into its tile on home goes on there.
    if (front != Front::Home || stage->linkedIcon(window.id).empty()) {
      const std::uint32_t id = window.id;
      stage->fade(id, foundation::Curve::timed(0.2F), [this, id] { stage->remove(id); });
    }
  }
  window.mapped = false;
  window.revealed = false;
  window.closing = false;
  window.closeTimer.reset();
  window.revealTimer.reset();
  if (quickSwitch) {
    commitSwitch();
  }
  if (window.id == active) {
    Toplevel* parent = window.parentIn(toplevels);
    active = 0;
    if (wasShown) {
      if (parent && parent->mapped && parent->revealed) {
        activate(*parent, false);
      } else {
        setFront(Front::Home);
      }
    }
  }
  if (front == Front::Recents) {
    if (recentWindows().empty()) {
      setFront(Front::Home);
    } else {
      layoutRecents(foundation::Curve::spring(0.35F, 1.0F));
    }
  }
  windowsChanged();
}

void Compositor::Impl::onDestroy(Toplevel& window) {
  if (window.mapped) {
    onUnmap(window);
  }
  std::erase_if(toplevels, [&window](const auto& each) { return each.get() == &window; });
  windowsChanged();
}

void Compositor::Impl::addToplevel(wlr_xdg_toplevel* handle) {
  auto owned = std::make_unique<Toplevel>();
  Toplevel* window = owned.get();
  window->id = ++lastWindow;
  window->handle = handle;
  window->tree = wlr_scene_xdg_surface_create(applications_, handle->base);
  handle->base->data = window->tree;
  wlr_scene_node_set_enabled(&window->tree->node, false);
  wlr_surface* surface = handle->base->surface;

  window->commit.connect(surface->events.commit, [this, window](void*) {
    wlr_xdg_surface* base = window->handle->base;
    if (base->initial_commit) {
      configureNew(*window);
      return;
    }
    if ((window->handle->parent && window->mapped) || std::exchange(window->replace, false)) {
      place(*window);
    }
    checkReveal(*window);
    if (stage->has(window->id)) {
      stage->repaint();
    }
    if (window->revealed && window->id == active) {
      requestSample(*window);
    }
  });
  window->map.connect(surface->events.map, [this, window](void*) { onMap(*window); });
  window->unmap.connect(surface->events.unmap, [this, window](void*) { onUnmap(*window); });
  const auto renamed = [this](void*) { windowsChanged(); };
  window->setTitle.connect(handle->events.set_title, renamed);
  window->setAppId.connect(handle->events.set_app_id, renamed);
  // Windows fill their area; such requests are still owed a configure.
  const auto answer = [window](void*) {
    if (window->handle->base->initialized) {
      wlr_xdg_surface_schedule_configure(window->handle->base);
    }
  };
  window->requestMaximize.connect(handle->events.request_maximize, answer);
  window->requestFullscreen.connect(handle->events.request_fullscreen, answer);
  // A client that draws a minimize control of its own goes home.
  window->requestMinimize.connect(handle->events.request_minimize, [this, window](void*) {
    if (front == Front::Application && window->id == active) {
      goHome(true);
    }
  });
  window->destroy.connect(handle->events.destroy, [this, window](void*) { onDestroy(*window); });
  toplevels.insert(toplevels.begin(), std::move(owned));
}

void Compositor::Impl::addPopup(wlr_xdg_popup* handle, wlr_scene_tree* parent) {
  auto owned = std::make_unique<Popup>();
  Popup* popup = owned.get();
  popup->handle = handle;
  wlr_scene_tree* tree = wlr_scene_xdg_surface_create(parent, handle->base);
  handle->base->data = tree;
  popup->commit.connect(handle->base->surface->events.commit, [this, popup, tree](void*) {
    if (!popup->handle->base->initial_commit) {
      return;
    }
    // The usable area in the coordinates of the popup's window.
    int x = 0;
    int y = 0;
    wlr_scene_node_coords(&tree->node.parent->node, &x, &y);
    const wlr_box area = {usableArea.x() - x, usableArea.y() - y, usableArea.width(),
                          usableArea.height()};
    wlr_xdg_popup_unconstrain_from_box(popup->handle, &area);
    wlr_xdg_surface_schedule_configure(popup->handle->base);
  });
  popup->destroy.connect(handle->events.destroy, [this, popup](void*) {
    std::erase_if(popups, [popup](const auto& each) { return each.get() == popup; });
  });
  popups.push_back(std::move(owned));
}

void Compositor::Impl::initializeX11() {
  // Xwayland starts when the first X11 client connects.
  xwayland = wlr_xwayland_create(display, waylandCompositor, true);
  if (!xwayland) {
    g_warning("compositor: X11 applications are not available");
    return;
  }
  wlr_xwayland_set_seat(xwayland, seat);
  listeners.newX11Surface.connect(xwayland->events.new_surface, [this](void* data) {
    addX11(static_cast<wlr_xwayland_surface*>(data));
  });
}

void Compositor::Impl::addX11(wlr_xwayland_surface* surface) {
  auto owned = std::make_unique<Toplevel>();
  Toplevel* window = owned.get();
  window->id = ++lastWindow;
  window->x11 = surface;

  const auto unmapped = [this, window] {
    if (window->mapped) {
      onUnmap(*window);
    }
    if (window->tree) {
      // The strips go with the tree that holds them.
      wlr_scene_node_destroy(&window->tree->node);
      window->tree = nullptr;
      window->strips = {};
    }
  };
  // The Wayland surface of an X11 window arrives, and may leave, later.
  window->associate.connect(surface->events.associate, [this, window, unmapped](void*) {
    wlr_surface* shown = window->x11->surface;
    window->map.connect(shown->events.map, [this, window](void*) {
      window->tree = wlr_scene_tree_create(applications_);
      wlr_scene_subsurface_tree_create(window->tree, window->x11->surface);
      wlr_scene_node_set_enabled(&window->tree->node, false);
      onMap(*window);
    });
    window->unmap.connect(shown->events.unmap, [unmapped](void*) { unmapped(); });
    window->commit.connect(shown->events.commit, [this, window](void*) {
      if (stage->has(window->id)) {
        stage->repaint();
      }
      if (window->revealed && window->id == active) {
        requestSample(*window);
      }
    });
  });
  window->dissociate.connect(surface->events.dissociate, [window](void*) {
    window->map.disconnect();
    window->unmap.disconnect();
    window->commit.disconnect();
  });
  window->requestConfigure.connect(surface->events.request_configure, [this, window](void* data) {
    const auto* event = static_cast<wlr_xwayland_surface_configure_event*>(data);
    if (window->unmanaged() || !window->mapped) {
      wlr_xwayland_surface_configure(window->x11, event->x, event->y, event->width, event->height);
    } else {
      place(*window);
    }
  });
  window->setGeometry.connect(surface->events.set_geometry, [this, window](void*) {
    if (window->unmanaged()) {
      place(*window);
    }
  });
  window->requestActivate.connect(surface->events.request_activate, [this, window](void*) {
    // X11 has no tokens; only the window in front may move its own focus.
    if (front == Front::Application && window->id == active) {
      activate(*window, false);
    }
  });
  const auto renamed = [this](void*) { windowsChanged(); };
  window->setTitle.connect(surface->events.set_title, renamed);
  window->setAppId.connect(surface->events.set_class, renamed);
  window->destroy.connect(surface->events.destroy, [this, window, unmapped](void*) {
    unmapped();
    onDestroy(*window);
  });
  toplevels.insert(toplevels.begin(), std::move(owned));
}

void Compositor::Impl::drawSurfaces(SkCanvas& canvas, wlr_surface* surface) const {
  Draw draw{&canvas, layerRenderer.get(), 1};
  wlr_surface_for_each_surface(surface, drawSurface, &draw);
}

void Compositor::Impl::drawWindow(SkCanvas& canvas, std::uint64_t id, const SkRect& rect,
                                  float alpha) {
  const Toplevel* window = find(static_cast<std::uint32_t>(id));
  if (!window || !window->surface()) {
    return;
  }
  wlr_box geometry{0, 0, window->surface()->current.width, window->surface()->current.height};
  if (!window->x11) {
    wlr_xdg_surface_get_geometry(window->handle->base, &geometry);
  }
  if (geometry.width <= 0 || geometry.height <= 0 || usableArea.isEmpty() || !window->tree) {
    return;
  }
  canvas.save();
  canvas.clipRect(rect);
  canvas.translate(rect.left(), rect.top());
  // The display scaled to rect, with the window where the scene shows it: a
  // dialog keeps its place and size, and a window that refused the size it was
  // given looks in a transition as it does at its end.
  const float scaled = rect.width() / static_cast<float>(screenRect().width());
  canvas.scale(scaled, scaled);
  const auto x = static_cast<float>(window->tree->node.x);
  const auto y = static_cast<float>(window->tree->node.y);
  if (window->strips[0] && window->strips[1]) {
    for (const wlr_scene_rect* strip : window->strips) {
      SkPaint paint;
      paint.setColor4f(
          {strip->color[0], strip->color[1], strip->color[2], strip->color[3] * alpha});
      canvas.drawRect(
          SkRect::MakeXYWH(x + static_cast<float>(strip->node.x),
                           y + static_cast<float>(strip->node.y), static_cast<float>(strip->width),
                           static_cast<float>(strip->height)),
          paint);
    }
  }
  canvas.translate(x - static_cast<float>(geometry.x), y - static_cast<float>(geometry.y));
  Draw draw{&canvas, layerRenderer.get(), alpha};
  wlr_surface_for_each_surface(window->surface(), drawSurface, &draw);
  canvas.restore();
}

namespace {

// The buffers that the scene graph shows in a tree, from the bottom up.
template <typename Visit>
void forEachBuffer(wlr_scene_tree* tree, const Visit& visit) {
  wlr_scene_node_for_each_buffer(
      &tree->node,
      [](wlr_scene_buffer* buffer, int x, int y, void* data) {
        (*static_cast<const Visit*>(data))(buffer, x, y);
      },
      const_cast<Visit*>(&visit));
}

}  // namespace

void Compositor::Impl::drawBelowOverlay(SkCanvas& canvas) const {
  const auto draw = [this, &canvas](wlr_scene_buffer* buffer, int x, int y) {
    if (stageLayer && buffer == stageLayer->node) {
      canvas.save();
      canvas.translate(static_cast<float>(x), static_cast<float>(y));
      stage->paint(canvas);
      canvas.restore();
    } else if (wlr_scene_surface* shown = wlr_scene_surface_try_from_buffer(buffer)) {
      Draw surface{&canvas, layerRenderer.get(), 1};
      drawSurface(shown->surface, x, y, &surface);
    }
  };
  for (wlr_scene_tree* tree : {backgroundTree, bottomTree}) {
    forEachBuffer(tree, draw);
  }
  // The strips are rectangles, which the walk over buffers leaves out.
  for (const auto& window : toplevels) {
    if (!applications_->node.enabled || !window->tree || !window->tree->node.enabled) {
      continue;
    }
    for (const wlr_scene_rect* strip : window->strips) {
      if (strip) {
        SkPaint paint;
        paint.setColor4f({strip->color[0], strip->color[1], strip->color[2], strip->color[3]});
        canvas.drawRect(
            SkRect::MakeXYWH(static_cast<float>(window->tree->node.x + strip->node.x),
                             static_cast<float>(window->tree->node.y + strip->node.y),
                             static_cast<float>(strip->width), static_cast<float>(strip->height)),
            paint);
      }
    }
  }
  for (wlr_scene_tree* tree : {applications_, stageTree, topTree}) {
    forEachBuffer(tree, draw);
  }
}

std::uint64_t Compositor::Impl::belowOverlayState() const {
  std::uint64_t state = 0;
  const auto mix = [&state](std::uint64_t value) {
    state ^= value + 0x9E3779B97F4A7C15ULL + (state << 6) + (state >> 2);
  };
  const auto add = [this, &mix](wlr_scene_buffer* buffer, int x, int y) {
    mix(reinterpret_cast<std::uintptr_t>(buffer));
    mix((static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) |
        static_cast<std::uint32_t>(y));
    if (stageLayer && buffer == stageLayer->node) {
      mix(stage->generation());
    } else if (wlr_scene_surface* shown = wlr_scene_surface_try_from_buffer(buffer)) {
      mix(shown->surface->current.seq);
    }
  };
  for (wlr_scene_tree* tree : {backgroundTree, bottomTree, applications_, stageTree, topTree}) {
    forEachBuffer(tree, add);
  }
  for (const auto& window : toplevels) {
    if (window->tree && window->tree->node.enabled && window->topColor && window->bottomColor) {
      mix((static_cast<std::uint64_t>(*window->topColor) << 32) | *window->bottomColor);
    }
  }
  return state;
}

}  // namespace veyrune::graphics
