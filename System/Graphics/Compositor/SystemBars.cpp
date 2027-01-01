// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Windows and the system bars drawn over them. A window with a safe area covers
// the whole display and keeps its content to the insets. Any other window is
// placed between the bars, and the strips above and below it take the colour of
// its edges, so that its background reaches the edges of the display without
// covering any of it. The colour of those edges also tells the bars whether to
// draw light or dark.

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <utility>

#include "Graphics/Compositor/Server.h"
#include "Graphics/Compositor/Stage.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPixmap.h"
#include "veyrune-safe-area-v1-protocol.h"

namespace veyrune::graphics {
namespace {

// Where along an edge its colour is read, and how often while a window draws.
constexpr int kSamples = 16;
constexpr std::chrono::milliseconds kSampleInterval{250};
// Content lighter than this takes dark bars.
constexpr float kLightContent = 0.5F;

float luminance(SkColor color) {
  return (0.2126F * static_cast<float>(SkColorGetR(color)) +
          0.7152F * static_cast<float>(SkColorGetG(color)) +
          0.0722F * static_cast<float>(SkColorGetB(color))) /
         255.0F;
}

// The middle one in lightness: a stray glyph or icon on the edge does not move it.
SkColor median(const std::array<SkColor, kSamples>& row) {
  std::array<SkColor, kSamples> sorted = row;
  std::sort(sorted.begin(), sorted.end(),
            [](SkColor a, SkColor b) { return luminance(a) < luminance(b); });
  return SkColorSetA(sorted[kSamples / 2], 0xFF);
}

// What one safe area object is for. The window may go first.
struct SafeArea {
  Compositor::Impl* server;
  std::uint32_t window = 0;
};

void destroyResource(wl_client*, wl_resource* resource) { wl_resource_destroy(resource); }

const struct veyrune_safe_area_v1_interface kSafeArea = {.destroy = destroyResource};

void safeAreaDestroyed(wl_resource* resource) {
  const std::unique_ptr<SafeArea> area(static_cast<SafeArea*>(wl_resource_get_user_data(resource)));
  area->server->removeSafeArea(area->window, resource);
}

void getSafeArea(wl_client* client, wl_resource* manager, std::uint32_t id, wl_resource* surface) {
  auto* server = static_cast<Compositor::Impl*>(wl_resource_get_user_data(manager));
  wl_resource* made = wl_resource_create(client, &veyrune_safe_area_v1_interface,
                                         wl_resource_get_version(manager), id);
  if (!made) {
    wl_client_post_no_memory(client);
    return;
  }
  auto area = std::make_unique<SafeArea>(SafeArea{server});
  wl_resource_set_implementation(made, &kSafeArea, area.release(), safeAreaDestroyed);
  if (!server->addSafeArea(wlr_surface_from_resource(surface), made)) {
    wl_resource_post_error(manager, VEYRUNE_SAFE_AREA_MANAGER_V1_ERROR_ALREADY_EXISTS,
                           "the surface has a safe area");
  }
}

const struct veyrune_safe_area_manager_v1_interface kManager = {.destroy = destroyResource,
                                                                .get_safe_area = getSafeArea};

void bindManager(wl_client* client, void* data, std::uint32_t version, std::uint32_t id) {
  wl_resource* resource = wl_resource_create(client, &veyrune_safe_area_manager_v1_interface,
                                             static_cast<int>(version), id);
  if (!resource) {
    wl_client_post_no_memory(client);
    return;
  }
  wl_resource_set_implementation(resource, &kManager, data, nullptr);
}

}  // namespace

void Compositor::Impl::initializeSystemBars() {
  wl_global_create(display, &veyrune_safe_area_manager_v1_interface, 1, this, bindManager);
}

bool Compositor::Impl::addSafeArea(wlr_surface* surface, wl_resource* resource) {
  for (const auto& window : toplevels) {
    if (window->x11 || window->surface() != surface) {
      continue;
    }
    if (window->safeArea) {
      return false;
    }
    static_cast<SafeArea*>(wl_resource_get_user_data(resource))->window = window->id;
    window->safeArea = resource;
    updateStrips(*window);
    place(*window);
  }
  return true;
}

void Compositor::Impl::removeSafeArea(std::uint32_t id, wl_resource* resource) {
  Toplevel* window = find(id);
  if (!window || window->safeArea != resource) {
    return;
  }
  window->safeArea = nullptr;
  // Placed on its next commit: a window on its way out stays where it is.
  window->replace = !stopping;
}

SkIRect Compositor::Impl::screenRect() const { return SkIRect::MakeSize(logicalSize()); }

SkIRect Compositor::Impl::areaOf(const Toplevel& window) const {
  return window.safeArea && !window.isChild() ? screenRect() : usableArea;
}

void Compositor::Impl::sendSafeArea(const Toplevel& window) {
  if (!window.safeArea) {
    return;
  }
  // A dialog lies between the bars already.
  const SkIRect screen = screenRect();
  const bool whole = !window.isChild() && !usableArea.isEmpty();
  veyrune_safe_area_v1_send_insets(window.safeArea, whole ? usableArea.top() : 0,
                                   whole ? screen.right() - usableArea.right() : 0,
                                   whole ? screen.bottom() - usableArea.bottom() : 0,
                                   whole ? usableArea.left() : 0);
}

void Compositor::Impl::updateStrips(Toplevel& window) {
  const bool wanted = window.tree && !window.safeArea && !window.isChild() && !window.unmanaged() &&
                      !usableArea.isEmpty() && window.topColor && window.bottomColor;
  if (!wanted) {
    for (wlr_scene_rect*& strip : window.strips) {
      if (strip) {
        wlr_scene_node_destroy(&strip->node);
        strip = nullptr;
      }
    }
    return;
  }
  // The window's tree is at the top left of the area between the bars.
  const SkIRect screen = screenRect();
  const std::array<SkIRect, 2> places = {
      SkIRect::MakeXYWH(0, -usableArea.top(), usableArea.width(), usableArea.top()),
      SkIRect::MakeXYWH(0, usableArea.height(), usableArea.width(),
                        screen.bottom() - usableArea.bottom())};
  const std::array<SkColor, 2> colors = {*window.topColor, *window.bottomColor};
  for (std::size_t i = 0; i < places.size(); ++i) {
    const std::array<float, 4> color = {static_cast<float>(SkColorGetR(colors[i])) / 255.0F,
                                        static_cast<float>(SkColorGetG(colors[i])) / 255.0F,
                                        static_cast<float>(SkColorGetB(colors[i])) / 255.0F, 1};
    wlr_scene_rect*& strip = window.strips[i];
    if (!strip) {
      strip =
          wlr_scene_rect_create(window.tree, places[i].width(), places[i].height(), color.data());
      if (!strip) {
        continue;
      }
    }
    wlr_scene_rect_set_size(strip, places[i].width(), places[i].height());
    wlr_scene_rect_set_color(strip, color.data());
    wlr_scene_node_set_position(&strip->node, places[i].x(), places[i].y());
  }
}

void Compositor::Impl::sampleEdges(Toplevel& window) {
  wlr_surface* surface = window.mapped ? window.surface() : nullptr;
  if (!surface || window.isChild() || window.unmanaged()) {
    return;
  }
  wlr_box geometry{0, 0, surface->current.width, surface->current.height};
  if (!window.x11) {
    wlr_xdg_surface_get_geometry(window.handle->base, &geometry);
  }
  if (geometry.width <= 0 || geometry.height <= 0) {
    return;
  }
  // The first and last row of the window, each in one row of samples.
  std::array<std::array<SkColor, kSamples>, 2> rows{};
  const SkPixmap pixels(SkImageInfo::Make(kSamples, 2, kBGRA_8888_SkColorType, kPremul_SkAlphaType),
                        rows.data(), sizeof(rows[0]));
  const bool read = layerRenderer->read(pixels, [&](SkCanvas& canvas) {
    const std::array<int, 2> lines = {geometry.y, geometry.y + geometry.height - 1};
    for (int row = 0; row < 2; ++row) {
      canvas.save();
      canvas.clipRect(SkRect::MakeXYWH(0, static_cast<float>(row), kSamples, 1));
      canvas.translate(0, static_cast<float>(row));
      canvas.scale(static_cast<float>(kSamples) / static_cast<float>(geometry.width), 1);
      canvas.translate(static_cast<float>(-geometry.x),
                       static_cast<float>(-lines[static_cast<std::size_t>(row)]));
      drawSurfaces(canvas, surface);
      canvas.restore();
    }
  });
  if (!read) {
    return;
  }
  const SkColor top = median(rows[0]);
  const SkColor bottom = median(rows[1]);
  if (window.topColor != top || window.bottomColor != bottom) {
    window.topColor = top;
    window.bottomColor = bottom;
    updateStrips(window);
    if (stage->has(window.id)) {
      stage->repaint();
    }
  }
  updateBarTones();
}

void Compositor::Impl::requestSample(Toplevel& window) {
  if (sampleTimer) {
    samplePending = window.id;
    return;
  }
  sampleEdges(window);
  sampleTimer = loop.after(kSampleInterval, [this] {
    sampleTimer.reset();
    if (Toplevel* next = find(std::exchange(samplePending, 0))) {
      requestSample(*next);
    }
  });
}

const Toplevel* Compositor::Impl::frontWindow() const {
  const Toplevel* window = front == Front::Application && !locked ? find(active) : nullptr;
  while (window && window->isChild()) {
    window = window->parentIn(toplevels);
  }
  // One still on its way does not lie under the bars yet: they follow what is
  // there until it arrives.
  if (window && stage && stage->has(window->id)) {
    return nullptr;
  }
  return window;
}

void Compositor::Impl::updateBarTones() {
  std::uint32_t top = 0;
  std::uint32_t bottom = 0;
  if (const Toplevel* window = frontWindow()) {
    const auto tone = [](SkColor color) -> std::uint32_t {
      return luminance(color) > kLightContent ? 2 : 1;
    };
    if (window->topColor) {
      top = tone(*window->topColor);
    }
    // Under the keyboard the indicator follows the appearance, as the keyboard.
    if (window->bottomColor && usableArea.bottom() >= screenRect().bottom() - navigationHeight()) {
      bottom = tone(*window->bottomColor);
    }
  }
  if (std::pair(top, bottom) != barTones) {
    barTones = {top, bottom};
    channel->sendBarTone(top, bottom);
  }
}

}  // namespace veyrune::graphics
