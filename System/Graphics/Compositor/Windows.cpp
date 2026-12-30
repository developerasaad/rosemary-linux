// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Application windows: maximized into the usable area, with dialogs centred over
// it. No decorations are drawn; the status bar has the close control.
#include <glib.h>

#include <algorithm>

#include "Graphics/Compositor/Server.h"
#include "Graphics/Compositor/Toplevel.h"

namespace veyrune::graphics {

void Compositor::Impl::initializeWindows() {
  xdgShell = wlr_xdg_shell_create(display, 5);
  listeners.newToplevel.connect(xdgShell->events.new_toplevel, [this](void* data) {
    addToplevel(static_cast<wlr_xdg_toplevel*>(data));
  });
  listeners.newPopup.connect(xdgShell->events.new_popup,
                             [this](void* data) { addPopup(static_cast<wlr_xdg_popup*>(data)); });

  wlr_server_decoration_manager_set_default_mode(wlr_server_decoration_manager_create(display),
                                                 WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);
  decorations = wlr_xdg_decoration_manager_v1_create(display);
  listeners.newDecoration.connect(decorations->events.new_toplevel_decoration, [this](void* data) {
    auto* decoration = static_cast<wlr_xdg_toplevel_decoration_v1*>(data);
    for (const auto& toplevel : toplevels) {
      if (toplevel->x11 || toplevel->handle != decoration->toplevel) {
        continue;
      }
      Toplevel* owner = toplevel.get();
      owner->decoration = decoration;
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
    for (const auto& toplevel : toplevels) {
      if (toplevel->mapped && toplevel->surface() == event->surface) {
        focusToplevel(toplevel.get());
        return;
      }
    }
  });

  idleInhibit = wlr_idle_inhibit_v1_create(display);
  listeners.newInhibitor.connect(idleInhibit->events.new_inhibitor, [this](void* data) {
    auto* inhibitor = static_cast<wlr_idle_inhibitor_v1*>(data);
    ++inhibitors;
    auto end = std::make_unique<Listener>();
    end->connect(inhibitor->events.destroy, [this, inhibitor](void*) {
      --inhibitors;
      inhibitorEnds.erase(inhibitor);
    });
    inhibitorEnds.emplace(inhibitor, std::move(end));
  });
}

Toplevel* Compositor::Impl::activeToplevel() const {
  for (auto it = toplevels.rbegin(); it != toplevels.rend(); ++it) {
    if ((*it)->mapped && !(*it)->unmanaged()) {
      return it->get();
    }
  }
  return nullptr;
}

Toplevel* Compositor::Impl::find(std::uint64_t id) const {
  for (const auto& toplevel : toplevels) {
    if (toplevel->id == id && toplevel->mapped && !toplevel->unmanaged()) {
      return toplevel.get();
    }
  }
  return nullptr;
}

void Compositor::Impl::changedWindows() {
  updateWindowVisibility();
  delegate.windowsChanged();
}

// Only the active window and its dialogs are shown: there is one application in
// front at a time.
void Compositor::Impl::updateWindowVisibility() {
  const bool shown = windowsVisible && !locked;
  wlr_scene_node_set_enabled(&applications->node, shown);
  Toplevel* active = activeToplevel();
  for (const auto& toplevel : toplevels) {
    if (!toplevel->tree) {
      continue;
    }
    const bool visible =
        toplevel.get() == active || toplevel->unmanaged() || (active && active->childOf(*toplevel));
    wlr_scene_node_set_enabled(&toplevel->tree->node, visible);
  }
  if (!seat) {
    return;
  }
  if (shown && active) {
    wlr_keyboard* keyboard = wlr_seat_get_keyboard(seat);
    wlr_surface* surface = active->surface();
    if (seat->keyboard_state.focused_surface != surface) {
      wlr_seat_keyboard_notify_enter(seat, surface, keyboard ? keyboard->keycodes : nullptr,
                                     keyboard ? keyboard->num_keycodes : 0,
                                     keyboard ? &keyboard->modifiers : nullptr);
    }
  } else {
    wlr_seat_keyboard_notify_clear_focus(seat);
    wlr_seat_pointer_notify_clear_focus(seat);
  }
  scheduleFrame();
}

void Compositor::Impl::focusToplevel(Toplevel* toplevel) {
  Toplevel* previous = activeToplevel();
  const auto found = std::find_if(toplevels.begin(), toplevels.end(),
                                  [toplevel](const auto& each) { return each.get() == toplevel; });
  if (found == toplevels.end()) {
    return;
  }
  std::rotate(found, found + 1, toplevels.end());
  const auto activate = [](Toplevel& window, bool active) {
    if (window.x11) {
      wlr_xwayland_surface_activate(window.x11, active);
    } else {
      wlr_xdg_toplevel_set_activated(window.handle, active);
    }
  };
  if (previous && previous != toplevel) {
    activate(*previous, false);
  }
  activate(*toplevel, true);
  if (toplevel->tree) {
    wlr_scene_node_raise_to_top(&toplevel->tree->node);
  }
  changedWindows();
}

void Compositor::Impl::place(Toplevel& toplevel) {
  if (windowArea.isEmpty()) {
    return;
  }
  if (toplevel.x11) {
    wlr_xwayland_surface* window = toplevel.x11;
    if (toplevel.unmanaged()) {
      if (toplevel.tree) {
        wlr_scene_node_set_position(&toplevel.tree->node, window->x, window->y);
      }
      return;
    }
    // A dialog keeps its size where it fits and is centred; others fill the area.
    int width = windowArea.width();
    int height = windowArea.height();
    if (window->parent && window->width > 0 && window->height > 0) {
      width = std::min<int>(window->width, width);
      height = std::min<int>(window->height, height);
    }
    const int x = windowArea.x() + (windowArea.width() - width) / 2;
    const int y = windowArea.y() + (windowArea.height() - height) / 2;
    wlr_xwayland_surface_configure(window, static_cast<std::int16_t>(x),
                                   static_cast<std::int16_t>(y), static_cast<std::uint16_t>(width),
                                   static_cast<std::uint16_t>(height));
    if (toplevel.tree) {
      wlr_scene_node_set_position(&toplevel.tree->node, x, y);
    }
    return;
  }
  if (!toplevel.handle->base->initialized) {
    return;
  }
  wlr_box geometry{};
  wlr_xdg_surface_get_geometry(toplevel.handle->base, &geometry);
  if (!toplevel.handle->parent) {
    wlr_xdg_toplevel_set_maximized(toplevel.handle, true);
    wlr_xdg_toplevel_set_size(toplevel.handle, windowArea.width(), windowArea.height());
    wlr_scene_node_set_position(&toplevel.tree->node, windowArea.x(), windowArea.y());
    return;
  }
  // A dialog keeps its own size, unless it does not fit.
  if (geometry.width > windowArea.width() || geometry.height > windowArea.height()) {
    wlr_xdg_toplevel_set_size(toplevel.handle, std::min(geometry.width, windowArea.width()),
                              std::min(geometry.height, windowArea.height()));
  }
  wlr_scene_node_set_position(
      &toplevel.tree->node, windowArea.x() + std::max(0, (windowArea.width() - geometry.width) / 2),
      windowArea.y() + std::max(0, (windowArea.height() - geometry.height) / 2));
}

void Compositor::Impl::placeAll() {
  for (const auto& toplevel : toplevels) {
    place(*toplevel);
  }
}

void Compositor::Impl::addToplevel(wlr_xdg_toplevel* handle) {
  auto owned = std::make_unique<Toplevel>();
  Toplevel* toplevel = owned.get();
  toplevel->id = ++lastWindow;
  toplevel->handle = handle;
  toplevel->tree = wlr_scene_xdg_surface_create(applications, handle->base);
  handle->base->data = toplevel->tree;
  wlr_surface* surface = handle->base->surface;

  toplevel->commit.connect(surface->events.commit, [this, toplevel](void*) {
    wlr_xdg_surface* base = toplevel->handle->base;
    if (base->initial_commit) {
      if (toplevel->decoration) {
        wlr_xdg_toplevel_decoration_v1_set_mode(toplevel->decoration,
                                                WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
      }
      // The answer to the first commit must be a configure.
      wlr_xdg_surface_schedule_configure(base);
      place(*toplevel);
    } else if (toplevel->handle->parent && toplevel->mapped) {
      place(*toplevel);
    }
  });
  toplevel->map.connect(surface->events.map, [this, toplevel](void*) {
    toplevel->mapped = true;
    place(*toplevel);
    focusToplevel(toplevel);
  });
  toplevel->unmap.connect(surface->events.unmap, [this, toplevel](void*) {
    toplevel->mapped = false;
    if (Toplevel* next = activeToplevel()) {
      focusToplevel(next);
    } else {
      changedWindows();
    }
  });
  const auto renamed = [this](void*) { delegate.windowsChanged(); };
  toplevel->setTitle.connect(handle->events.set_title, renamed);
  toplevel->setAppId.connect(handle->events.set_app_id, renamed);
  // Windows are always maximized; such requests are still owed a configure.
  const auto answer = [toplevel](void*) {
    if (toplevel->handle->base->initialized) {
      wlr_xdg_surface_schedule_configure(toplevel->handle->base);
    }
  };
  toplevel->requestMaximize.connect(handle->events.request_maximize, answer);
  toplevel->requestFullscreen.connect(handle->events.request_fullscreen, answer);
  toplevel->destroy.connect(handle->events.destroy, [this, toplevel](void*) {
    std::erase_if(toplevels, [toplevel](const auto& each) { return each.get() == toplevel; });
    changedWindows();
  });
  toplevels.insert(toplevels.begin(), std::move(owned));
}

void Compositor::Impl::addPopup(wlr_xdg_popup* handle) {
  wlr_xdg_surface* parent =
      handle->parent ? wlr_xdg_surface_try_from_wlr_surface(handle->parent) : nullptr;
  if (!parent || !parent->data) {
    return;
  }
  auto owned = std::make_unique<Popup>();
  Popup* popup = owned.get();
  popup->handle = handle;
  auto* tree =
      wlr_scene_xdg_surface_create(static_cast<wlr_scene_tree*>(parent->data), handle->base);
  handle->base->data = tree;
  popup->commit.connect(handle->base->surface->events.commit, [this, popup, tree](void*) {
    if (!popup->handle->base->initial_commit) {
      return;
    }
    // The usable area in the coordinates of the popup's window.
    int x = 0;
    int y = 0;
    wlr_scene_node_coords(&tree->node.parent->node, &x, &y);
    const wlr_box area = {windowArea.x() - x, windowArea.y() - y, windowArea.width(),
                          windowArea.height()};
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

void Compositor::Impl::addX11(wlr_xwayland_surface* window) {
  auto owned = std::make_unique<Toplevel>();
  Toplevel* toplevel = owned.get();
  toplevel->id = ++lastWindow;
  toplevel->x11 = window;

  const auto unmapped = [this, toplevel] {
    toplevel->mapped = false;
    if (toplevel->tree) {
      wlr_scene_node_destroy(&toplevel->tree->node);
      toplevel->tree = nullptr;
    }
  };
  // The Wayland surface of an X11 window arrives, and may leave, later.
  toplevel->associate.connect(window->events.associate, [this, toplevel, unmapped](void*) {
    wlr_surface* surface = toplevel->x11->surface;
    toplevel->map.connect(surface->events.map, [this, toplevel](void*) {
      toplevel->tree = wlr_scene_tree_create(applications);
      wlr_scene_subsurface_tree_create(toplevel->tree, toplevel->x11->surface);
      toplevel->mapped = true;
      place(*toplevel);
      if (toplevel->unmanaged()) {
        updateWindowVisibility();
      } else {
        focusToplevel(toplevel);
      }
    });
    toplevel->unmap.connect(surface->events.unmap, [this, toplevel, unmapped](void*) {
      unmapped();
      if (Toplevel* next = activeToplevel(); next && !toplevel->unmanaged()) {
        focusToplevel(next);
      } else {
        changedWindows();
      }
    });
  });
  toplevel->dissociate.connect(window->events.dissociate, [toplevel](void*) {
    toplevel->map.disconnect();
    toplevel->unmap.disconnect();
  });
  toplevel->requestConfigure.connect(
      window->events.request_configure, [this, toplevel](void* data) {
        const auto* event = static_cast<wlr_xwayland_surface_configure_event*>(data);
        if (toplevel->unmanaged() || !toplevel->mapped) {
          wlr_xwayland_surface_configure(toplevel->x11, event->x, event->y, event->width,
                                         event->height);
        } else {
          place(*toplevel);
        }
      });
  toplevel->setGeometry.connect(window->events.set_geometry, [this, toplevel](void*) {
    if (toplevel->unmanaged()) {
      place(*toplevel);
    }
  });
  toplevel->requestActivate.connect(window->events.request_activate, [this, toplevel](void*) {
    if (toplevel->mapped && !toplevel->unmanaged()) {
      focusToplevel(toplevel);
    }
  });
  const auto renamed = [this](void*) { delegate.windowsChanged(); };
  toplevel->setTitle.connect(window->events.set_title, renamed);
  toplevel->setAppId.connect(window->events.set_class, renamed);
  toplevel->destroy.connect(window->events.destroy, [this, toplevel, unmapped](void*) {
    unmapped();
    std::erase_if(toplevels, [toplevel](const auto& each) { return each.get() == toplevel; });
    changedWindows();
  });
  toplevels.insert(toplevels.begin(), std::move(owned));
}

}  // namespace veyrune::graphics
