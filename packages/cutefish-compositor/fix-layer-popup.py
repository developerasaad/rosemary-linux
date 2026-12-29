#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""Configure, but do not show, the popup of a layer surface.

wvkbd ignores all input until its key preview popup has been configured. Run
after add-layer-shell.py.
"""
import pathlib


def edit(path, old, new):
    p = pathlib.Path(path)
    s = p.read_text()
    assert s.count(old) == 1, (path, old, s.count(old))
    p.write_text(s.replace(old, new))


layer = "src/wayland/protocols/layer_shell.cpp"
edit(layer, """        // get_popup: dismissed; a client then draws without it.
        [](wl_client *, wl_resource *, wl_resource *popup) {
            adoptParentlessPopup(popup, nullptr, base::Point(),
                                 [](wm::ShellSurface *, const base::Rect &) { return false; });
        },""", """        // get_popup: configured but never shown.
        [](wl_client *, wl_resource *, wl_resource *popup) { configureHiddenPopup(popup); },""")

header = "src/wayland/protocols/xdg_shell.h"
edit(header, "ParentlessPopupResult adoptParentlessPopup(",
     """// Completes the configure sequence of a parentless popup without mapping it.
void configureHiddenPopup(wl_resource* popupResource);

ParentlessPopupResult adoptParentlessPopup(""")

source = "src/wayland/protocols/xdg_shell.cpp"
edit(source, "wl_global* createXdgShellGlobal(", """void configureHiddenPopup(wl_resource* popupResource)
{
    auto* popup = getUserDataAs<WaylandPopup>(popupResource);
    ShellSurface* shellSurface = popup->shellSurface();
    if (!shellSurface || !popup->waitingPositioner || shellSurface->hasRole())
        return;
    const base::Rect bounds = popup->waitingPositioner->calculateBounds(base::Rect(), base::Point()).toRect();
    popup->waitingPositioner.reset();
    shellSurface->configureHidden(bounds);
}

wl_global* createXdgShellGlobal(""")

shell_h = "src/wm/shell_surface.h"
edit(shell_h, "    void configurePopup();\n", """    void configurePopup();
    // Hides the surface and sends it one popup configure that it may acknowledge.
    void configureHidden(const base::Rect &bounds);
""")

popup_cpp = "src/wm/shell_surface_popup.cpp"
edit(popup_cpp, "void ShellSurface::sendPopupConfigure(", """void ShellSurface::configureHidden(const base::Rect &bounds)
{
    if (!m_surface || !m_popupConfigureCallback)
        return;
    const std::shared_ptr<ShellSurface *> self = m_self;
    m_surface->setHidden(true);
    if (!*self)
        return;
    Config config {};
    config.serial = m_popupConfigureCallback(bounds);
    m_pendingConfigs.push_back(config);
}

void ShellSurface::sendPopupConfigure(""")
