#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""Add layer-shell for the wvkbd on-screen keyboard to cutefish-compositor.

Run once in a checkout (commit 1140e12), after add-login-keyboard.py.
"""
import pathlib
import shutil

HERE = pathlib.Path(__file__).resolve().parent


def edit(path, old, new):
    p = pathlib.Path(path)
    s = p.read_text()
    assert s.count(old) == 1, (path, old, s.count(old))
    p.write_text(s.replace(old, new))


for name in ("layer_shell.h", "layer_shell.cpp"):
    shutil.copy(HERE / name, pathlib.Path("src/wayland/protocols") / name)
shutil.copy(HERE / "wlr-layer-shell-unstable-v1.xml", "protocols/")

cmake = "CMakeLists.txt"
edit(cmake, "cutefish_wayland_protocol(ext-idle-notify-v1\n",
     "cutefish_wayland_protocol(wlr-layer-shell-unstable-v1\n"
     "    ${CMAKE_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml)\n"
     "cutefish_wayland_protocol(ext-idle-notify-v1\n")
edit(cmake, "    src/wayland/protocols/window_placement.cpp\n",
     "    src/wayland/protocols/layer_shell.cpp\n"
     "    src/wayland/protocols/layer_shell.h\n"
     "    ${wlr-layer-shell-unstable-v1_SOURCES}\n"
     "    src/wayland/protocols/window_placement.cpp\n")

header = "src/wayland/protocol_globals.h"
edit(header, "struct WaylandSeat;\n", "struct LayerShell;\nstruct WaylandSeat;\n")
edit(header, "    std::unique_ptr<PrivilegedClients> m_privileged;\n",
     "    std::unique_ptr<PrivilegedClients> m_privileged;\n    std::unique_ptr<LayerShell> m_layerShell;\n")

source = "src/wayland/protocol_globals.cpp"
edit(source, '#include "wayland/protocol_globals.h"\n',
     '#include "wayland/protocol_globals.h"\n\n#include "wayland/protocols/layer_shell.h"\n')
edit(source, "    m_privileged->addRestrictedGlobal(m_windowPlacement->global(), authorize);\n",
     """    m_privileged->addRestrictedGlobal(m_windowPlacement->global(), authorize);

    m_layerShell = std::make_unique<LayerShell>(
            LayerShell {m_deps.windowManager, m_deps.inputMethodPopupLayer});
    wl_global *layerShell = createLayerShellGlobal(m_deps.server->display(), m_layerShell.get());
    if (!layerShell)
        return false;
    m_privileged->addRestrictedGlobal(layerShell, authorize);
""")

edit("src/core/compositor_shell.cpp", 'withExecutables({"/usr/bin/reef"}, m_options.windowPlacementClients)',
     'withExecutables({"/usr/bin/reef", "/usr/bin/wvkbd-mobintl"},\n'
     '                            m_options.windowPlacementClients)')
