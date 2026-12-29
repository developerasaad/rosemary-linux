// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Copyright 2026 The rosemary port
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "wayland/protocols/layer_shell.h"

#include <algorithm>
#include <memory>

#include <wayland-server-core.h>

#include "base/geometry.h"
#include "base/signal.h"
#include "compositor/surface.h"
#include "compositor/surface_observer.h"
#include "display/display_manager.h"
#include "wayland/protocols/wl_compositor.h"
#include "wayland/protocols/xdg_shell.h"
#include "wayland/server_util.h"
#include "wlr-layer-shell-unstable-v1-server-protocol.h"
#include "wm/window_manager.h"

namespace cutefish::wayland {
namespace {

constexpr uint32_t kTop = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP;
constexpr uint32_t kBottom = ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
constexpr uint32_t kLeft = ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT;
constexpr uint32_t kRight = ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;

class LayerSurface : public compositor::SurfaceObserver
{
public:
    LayerSurface(LayerShell *shell, compositor::Surface *surface, wl_resource *resource)
        : m_shell(shell)
        , m_surface(surface)
        , m_resource(resource)
    {
        surface->setHasRole(true);
        surface->addSurfaceObserver(this);
        hide();
        m_outputsChanged = shell->windowManager->outputsChanged.connect([this] {
            if (m_configured) {
                configure();
                place();
            }
        });
    }

    ~LayerSurface() override
    {
        m_outputsChanged.reset();
        m_shell->windowManager->clearExclusiveZone(this);
        if (m_surface) {
            m_surface->removeSurfaceObserver(this);
            hide();
        }
    }

    void onSurfaceDestroying(compositor::Surface *) override
    {
        m_surface = nullptr;
        m_mapped = false;
        m_shell->windowManager->clearExclusiveZone(this);
    }

    void onSurfaceCommit(compositor::Surface *) override
    {
        if (!m_surface)
            return;
        if (!m_configured || m_changed) {
            configure();
            m_changed = false;
        }
        const base::Size size = m_surface->contentSize();
        if (size.width() > 0 && size.height() > 0) {
            place();
        } else if (m_mapped) {
            m_shell->windowManager->clearExclusiveZone(this);
            hide();
        }
    }

    base::Size size;
    uint32_t anchor = 0;
    int exclusiveZone = 0;
    struct {
        int top = 0, right = 0, bottom = 0, left = 0;
    } margin;

    // Set by requests; applied on the next commit.
    void changed() { m_changed = true; }

private:
    base::Rect output() const
    {
        const auto *displays = m_shell->windowManager->displayManager();
        if (displays && displays->applied()) {
            for (const auto &logical : displays->applied()->logicalDisplays) {
                if (logical.primary)
                    return logical.bounds;
            }
        }
        return {};
    }

    void configure()
    {
        const base::Rect bounds = output();
        if (bounds.isEmpty())
            return;
        int width = size.width();
        int height = size.height();
        if (width == 0)
            width = bounds.width() - margin.left - margin.right;
        if (height == 0)
            height = bounds.height() - margin.top - margin.bottom;
        width = std::clamp(width, 1, bounds.width());
        height = std::clamp(height, 1, bounds.height());
        m_configured = true;
        zwlr_layer_surface_v1_send_configure(
                m_resource, wl_display_next_serial(wl_client_get_display(wl_resource_get_client(m_resource))),
                uint32_t(width), uint32_t(height));
    }

    void place()
    {
        const base::Rect bounds = output();
        if (!m_surface || bounds.isEmpty())
            return;
        const base::Size content = m_surface->contentSize();
        int x = bounds.x() + (bounds.width() - content.width()) / 2;
        int y = bounds.y() + (bounds.height() - content.height()) / 2;
        if ((anchor & (kLeft | kRight)) == kLeft)
            x = bounds.x() + margin.left;
        else if ((anchor & (kLeft | kRight)) == kRight)
            x = bounds.x() + bounds.width() - content.width() - margin.right;
        if ((anchor & (kTop | kBottom)) == kTop)
            y = bounds.y() + margin.top;
        else if ((anchor & (kTop | kBottom)) == kBottom)
            y = bounds.y() + bounds.height() - content.height() - margin.bottom;

        const auto alive = m_surface->lifetimeToken();
        m_surface->setPosition(base::Point(x, y));
        if (!m_mapped && *alive) {
            m_mapped = true;
            m_surface->reparentNode(m_shell->layer);
            m_surface->setHidden(false);
        }
        const uint32_t vertical = anchor & (kTop | kBottom);
        if (exclusiveZone > 0 && (vertical == kTop || vertical == kBottom)) {
            m_shell->windowManager->setExclusiveZone(
                    this, vertical == kTop ? wm::ScreenEdge::Top : wm::ScreenEdge::Bottom, exclusiveZone);
        } else {
            m_shell->windowManager->clearExclusiveZone(this);
        }
    }

    void hide()
    {
        m_mapped = false;
        const auto alive = m_surface->lifetimeToken();
        m_surface->setHidden(true);
        if (*alive)
            (*alive)->reparentNode(nullptr);
    }

    LayerShell *m_shell;
    compositor::Surface *m_surface;
    wl_resource *m_resource;
    bool m_configured = false;
    bool m_changed = false;
    bool m_mapped = false;
    base::Subscription m_outputsChanged;
};

LayerSurface *self(wl_resource *resource)
{
    return getUserDataAs<LayerSurface>(resource);
}

const struct zwlr_layer_surface_v1_interface kLayerSurfaceImplementation = {
        // set_size
        [](wl_client *, wl_resource *r, uint32_t width, uint32_t height) {
            self(r)->size = base::Size(int(std::min(width, 1u << 15)), int(std::min(height, 1u << 15)));
            self(r)->changed();
        },
        // set_anchor
        [](wl_client *, wl_resource *r, uint32_t anchor) {
            self(r)->anchor = anchor;
            self(r)->changed();
        },
        // set_exclusive_zone
        [](wl_client *, wl_resource *r, int32_t zone) {
            self(r)->exclusiveZone = std::min(zone, 1 << 15);
        },
        // set_margin
        [](wl_client *, wl_resource *r, int32_t top, int32_t right, int32_t bottom, int32_t left) {
            self(r)->margin = {top, right, bottom, left};
            self(r)->changed();
        },
        // set_keyboard_interactivity: these surfaces never take the keyboard.
        [](wl_client *, wl_resource *, uint32_t) {},
        // get_popup: dismissed; a client then draws without it.
        [](wl_client *, wl_resource *, wl_resource *popup) {
            adoptParentlessPopup(popup, nullptr, base::Point(),
                                 [](wm::ShellSurface *, const base::Rect &) { return false; });
        },
        // ack_configure
        [](wl_client *, wl_resource *, uint32_t) {},
        // destroy
        [](wl_client *, wl_resource *r) { wl_resource_destroy(r); },
};

const struct zwlr_layer_shell_v1_interface kLayerShellImplementation = {
        [](wl_client *client, wl_resource *resource, uint32_t id, wl_resource *surfaceResource,
           wl_resource *, uint32_t, const char *) {
            auto *shell = static_cast<LayerShell *>(wl_resource_get_user_data(resource));
            compositor::Surface *surface = surfaceFromResource(surfaceResource);
            if (!surface || surface->hasRole()) {
                wl_resource_post_error(resource, ZWLR_LAYER_SHELL_V1_ERROR_ROLE,
                                       "the surface already has a role");
                return;
            }
            wl_resource *layerSurface = wl_resource_create(client, &zwlr_layer_surface_v1_interface,
                                                           wl_resource_get_version(resource), id);
            if (!layerSurface) {
                wl_client_post_no_memory(client);
                return;
            }
            setImplementation(layerSurface, &kLayerSurfaceImplementation,
                              std::make_unique<LayerSurface>(shell, surface, layerSurface));
        },
};

void bindLayerShell(wl_client *client, void *data, uint32_t version, uint32_t id)
{
    wl_resource *resource = wl_resource_create(client, &zwlr_layer_shell_v1_interface, int(version), id);
    if (!resource) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(resource, &kLayerShellImplementation, data, nullptr);
}

} // namespace

wl_global *createLayerShellGlobal(wl_display *display, LayerShell *shell)
{
    return wl_global_create(display, &zwlr_layer_shell_v1_interface, 1, shell, bindLayerShell);
}

} // namespace cutefish::wayland
