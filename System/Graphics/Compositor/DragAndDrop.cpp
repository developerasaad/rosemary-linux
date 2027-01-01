// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Drags between surfaces (wl_data_device). The compositor routes them and draws
// what follows the finger; what is dragged, and what a drop does with it, is the
// clients'. A drag takes no part in system gestures. Resting on the navigation
// area brings recents, where resting on a card brings its window and beside the
// cards home, so that a drag reaches any other application.

#include <glib.h>

#include <chrono>
#include <cmath>
#include <utility>
#include <vector>

#include "Graphics/Compositor/Server.h"

namespace veyrune::graphics {
namespace {

// How long a drag rests before it brings something.
constexpr std::chrono::milliseconds kRest{600};
// Longer beside the cards, as passing over that space is common.
constexpr std::chrono::milliseconds kBackdropRest{900};

// The clock of input events, as libinput reports it.
std::uint32_t eventTime() { return static_cast<std::uint32_t>(g_get_monotonic_time() / 1000); }

}  // namespace

void Compositor::Impl::initializeDragAndDrop() {
  listeners.requestStartDrag.connect(seat->events.request_start_drag, [this](void* data) {
    const auto* event = static_cast<wlr_seat_request_start_drag_event*>(data);
    // Only from a press that the client holds.
    if (!locked) {
      if (wlr_seat_validate_pointer_grab_serial(seat, event->origin, event->serial)) {
        wlr_seat_start_pointer_drag(seat, event->drag, event->serial);
        return;
      }
      wlr_touch_point* point = nullptr;
      if (wlr_seat_validate_touch_grab_serial(seat, event->origin, event->serial, &point)) {
        wlr_seat_start_touch_drag(seat, event->drag, event->serial, point);
        return;
      }
    }
    // Refused, so that the client learns.
    wlr_data_source_destroy(event->drag->source);
  });
  listeners.startDrag.connect(seat->events.start_drag, [this](void* data) {
    auto* handle = static_cast<wlr_drag*>(data);
    auto started = std::make_unique<DragSession>();
    started->handle = handle;
    started->touch =
        handle->grab_type == WLR_DRAG_GRAB_KEYBOARD_TOUCH ? handle->touch_id : kPointerTouch;
    if (const auto found = touches.find(started->touch); found != touches.end()) {
      started->at = found->second.last;
      // Neither a tap nor, at an edge, Back.
      found->second.moved = true;
    }
    if (backTouch == started->touch) {
      backTouch.reset();
      stage->setBack(std::nullopt);
    }
    if (handle->icon) {
      started->icon = wlr_scene_drag_icon_create(dragTree, handle->icon);
      if (started->icon) {
        wlr_scene_node_set_position(&started->icon->node,
                                    static_cast<int>(std::lround(started->at.x())),
                                    static_cast<int>(std::lround(started->at.y())));
      }
    }
    started->destroy.connect(handle->events.destroy, [this](void*) {
      // The icon goes with the drag's.
      drag.reset();
      if (!stopping) {
        // The keyboard stayed with the drag meanwhile.
        updateFocus();
        scheduleFrame();
      }
    });
    drag = std::move(started);
  });
}

wlr_surface* Compositor::Impl::surfaceAt(double x, double y, double* sx, double* sy) const {
  wlr_scene_node* found = wlr_scene_node_at(&scene->tree.node, x, y, sx, sy);
  if (!found || found->type != WLR_SCENE_NODE_BUFFER) {
    return nullptr;
  }
  wlr_scene_surface* shown = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(found));
  return shown ? shown->surface : nullptr;
}

void Compositor::Impl::dragMotion(double x, double y, std::uint32_t time) {
  drag->at = {static_cast<float>(x), static_cast<float>(y)};
  // A client may destroy its icon, and the scene node with it, mid-drag.
  if (drag->icon && drag->handle->icon) {
    wlr_scene_node_set_position(&drag->icon->node, static_cast<int>(std::lround(x)),
                                static_cast<int>(std::lround(y)));
  }
  // The pointer's drag follows its focus as the pointer moves.
  if (drag->touch != kPointerTouch) {
    focusDrag(time);
  }
  dragRest(drag->at);
}

// The finger's drag follows what is under it. Over something that is no surface,
// as a window in a transition, the last destination is told that it left.
void Compositor::Impl::focusDrag(std::uint32_t time) {
  double sx = 0;
  double sy = 0;
  if (wlr_surface* surface = surfaceAt(static_cast<double>(drag->at.x()),
                                       static_cast<double>(drag->at.y()), &sx, &sy)) {
    wlr_seat_touch_point_focus(seat, surface, time, drag->touch, sx, sy);
    wlr_seat_touch_notify_motion(seat, time, drag->touch, sx, sy);
  } else if (wlr_touch_point* point = wlr_seat_touch_get_point(seat, drag->touch);
             point && drag->handle->focus) {
    // The grab hears of a new focus only through this.
    wlr_seat_touch_point_clear_focus(seat, time, drag->touch);
    wlr_seat_touch_grab* grab = seat->touch_state.grab;
    grab->interface->enter(grab, time, point);
  }
}

// Windows and surfaces move under a finger that rests, as in a transition.
void Compositor::Impl::refocusDrag() {
  if (drag && drag->touch != kPointerTouch) {
    focusDrag(eventTime());
  }
}

void Compositor::Impl::dragRest(SkPoint point) {
  using Rest = DragSession::Rest;
  Rest rest = Rest::None;
  std::uint32_t card = 0;
  if (options.mode == SessionMode::Session && !locked) {
    const int bar = navigationHeight();
    const bool inBar = bar > 0 && point.y() >= static_cast<float>(logicalSize().height() - bar);
    if (front != Front::Recents) {
      rest = inBar ? Rest::Navigation : Rest::None;
    } else if (!inBar) {
      rest = Rest::Backdrop;
      const std::vector<Toplevel*> windows = cardWindows();
      for (std::size_t i = 0; i < windows.size(); ++i) {
        if (cardPose(static_cast<int>(i)).rect.contains(point.x(), point.y())) {
          rest = Rest::Card;
          card = windows[i]->id;
        }
      }
    }
  }
  if (rest == drag->rest && card == drag->card) {
    return;
  }
  drag->rest = rest;
  drag->card = card;
  drag->timer.reset();
  if (rest == Rest::None) {
    return;
  }
  drag->timer = loop.after(rest == Rest::Backdrop ? kBackdropRest : kRest, [this] {
    drag->timer.reset();
    dragRested();
  });
}

void Compositor::Impl::dragRested() {
  using Rest = DragSession::Rest;
  switch (drag->rest) {
    case Rest::Navigation:
      showRecents();
      break;
    case Rest::Card:
      if (Toplevel* window = find(drag->card)) {
        commitSwitch();
        activate(*window, true);
      }
      break;
    case Rest::Backdrop:
      goHome(true);
      break;
    case Rest::None:
      break;
  }
  if (drag) {
    dragRest(drag->at);
  }
}

// Before the release is passed to the clients: a drop only onto what has taken
// the drag where the finger is. Elsewhere, and on a card in recents, it is
// cancelled.
void Compositor::Impl::dragRelease() {
  if (!drag) {
    return;
  }
  const SkPoint at = drag->at;
  if (front == Front::Recents && !locked) {
    std::uint32_t card = 0;
    const std::vector<Toplevel*> windows = cardWindows();
    for (std::size_t i = 0; i < windows.size(); ++i) {
      if (cardPose(static_cast<int>(i)).rect.contains(at.x(), at.y())) {
        card = windows[i]->id;
      }
    }
    cancelDrag();
    if (Toplevel* window = find(card)) {
      activate(*window, true);
    }
    return;
  }
  double sx = 0;
  double sy = 0;
  const wlr_surface* surface =
      surfaceAt(static_cast<double>(at.x()), static_cast<double>(at.y()), &sx, &sy);
  const wlr_data_source* carried = drag->handle->source;
  const bool taken =
      surface && surface == drag->handle->focus &&
      (!carried || (carried->accepted &&
                    carried->current_dnd_action != WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE));
  if (!taken) {
    cancelDrag();
  }
}

void Compositor::Impl::cancelDrag() {
  if (!drag) {
    return;
  }
  // Each ends the drag, which drops this session.
  if (drag->handle->source) {
    // The client is told that it was cancelled.
    wlr_data_source_destroy(drag->handle->source);
  } else if (drag->touch == kPointerTouch) {
    wlr_seat_pointer_end_grab(seat);
  } else {
    wlr_seat_touch_end_grab(seat);
  }
}

}  // namespace veyrune::graphics
